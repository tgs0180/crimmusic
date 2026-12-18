// The iPhone version (see Host.hpp). Objective-C++, like Platform.mm.
#include "Host.hpp"
#import <Foundation/Foundation.h>
#import <PhotosUI/PhotosUI.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include <SDL3/SDL.h>
#include <mutex>

static std::mutex pickMutex;
static host::Pick pickedKind = host::Pick::None;
static std::filesystem::path pickedFile;

static NSString* text(const std::string& s) {
    NSString* result = [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding];
    return result != nil ? result : @"";
}

static void picked(host::Pick kind, NSURL* url) {
    std::lock_guard<std::mutex> lock(pickMutex);
    pickedFile = std::filesystem::path(url.path.UTF8String);
    pickedKind = kind;
}

static UIViewController* topController(SDL_Window* window) {
    UIWindow* uiWindow = (__bridge UIWindow*)SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, nullptr);
    UIViewController* controller = uiWindow.rootViewController;
    while (controller.presentedViewController != nil) controller = controller.presentedViewController;
    return controller;
}

// ------------------------------------------------------------------ pickers
@interface CrimPickDelegate : NSObject <UIDocumentPickerDelegate, PHPickerViewControllerDelegate>
@end

@implementation CrimPickDelegate
- (void)documentPicker:(UIDocumentPickerViewController*)controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls {
    // (asCopy: iOS already made us our own copy, so no permission is needed)
    if (urls.firstObject != nil) picked(host::Pick::Backup, urls.firstObject);
}

- (void)picker:(PHPickerViewController*)picker didFinishPicking:(NSArray<PHPickerResult*>*)results {
    [picker dismissViewControllerAnimated:YES completion:nil];
    NSItemProvider* provider = results.firstObject.itemProvider;
    if (provider == nil || ![provider canLoadObjectOfClass:[UIImage class]]) return;
    [provider loadObjectOfClass:[UIImage class] completionHandler:^(id<NSItemProviderReading> object, NSError* error) {
        UIImage* image = (UIImage*)object;
        if (image == nil) return;
        // Photos are huge (and often HEIC, which MP3 players can't read):
        // make a square JPEG of at most 1000 x 1000.
        CGFloat side = MIN(image.size.width, image.size.height);
        CGFloat size = MIN(side, 1000);
        if (size < 1) return;
        UIGraphicsImageRendererFormat* format = [UIGraphicsImageRendererFormat defaultFormat];
        format.scale = 1;
        format.opaque = YES;
        UIGraphicsImageRenderer* renderer = [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(size, size) format:format];
        UIImage* square = [renderer imageWithActions:^(UIGraphicsImageRendererContext* context) {
            CGFloat scale = size / side;
            CGFloat w = image.size.width * scale, h = image.size.height * scale;
            [image drawInRect:CGRectMake((size - w) / 2, (size - h) / 2, w, h)];
        }];
        NSString* name = [NSString stringWithFormat:@"cover-%@.jpg", [NSUUID UUID].UUIDString];
        NSURL* target = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:name]];
        if ([UIImageJPEGRepresentation(square, 0.9) writeToURL:target atomically:YES]) picked(host::Pick::Picture, target);
    }];
}
@end

namespace host {

void pickFile(SDL_Window* window, Pick kind) {
    // The pickers only keep a weak pointer to their delegate, so keep ours alive here.
    static CrimPickDelegate* delegate = [[CrimPickDelegate alloc] init];
    UIViewController* top = topController(window);
    if (top == nil) return;
    if (kind == Pick::Picture) {
        PHPickerConfiguration* configuration = [[PHPickerConfiguration alloc] init];
        configuration.filter = [PHPickerFilter imagesFilter];
        configuration.selectionLimit = 1;
        PHPickerViewController* picker = [[PHPickerViewController alloc] initWithConfiguration:configuration];
        picker.delegate = delegate;
        picker.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
        [top presentViewController:picker animated:YES completion:nil];
    }
    else if (kind == Pick::Backup) {
        UIDocumentPickerViewController* picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[UTTypeJSON] asCopy:YES];
        picker.delegate = delegate;
        picker.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
        [top presentViewController:picker animated:YES completion:nil];
    }
}

Pick takePicked(std::filesystem::path& file) {
    std::lock_guard<std::mutex> lock(pickMutex);
    Pick kind = pickedKind;
    pickedKind = Pick::None;
    if (kind != Pick::None) file = pickedFile;
    return kind;
}

// ------------------------------------------------------------------ share sheet
std::string shareFile(SDL_Window* window, const std::filesystem::path& file) {
    UIViewController* top = topController(window);
    if (top == nil) return "Could not open the share sheet";
    NSURL* url = [NSURL fileURLWithPath:text(file.string())];
    UIActivityViewController* sheet = [[UIActivityViewController alloc] initWithActivityItems:@[url] applicationActivities:nil];
    sheet.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
    [top presentViewController:sheet animated:YES completion:nil];
    return "";
}

// ------------------------------------------------------------------ files
bool moveToTrash(const std::filesystem::path& file) {
    // iOS has no trash for apps, so the song is really deleted.
    NSError* error = nil;
    BOOL ok = [[NSFileManager defaultManager] removeItemAtURL:[NSURL fileURLWithPath:text(file.string())] error:&error];
    if (!ok) NSLog(@"crimmusic: delete failed: %@", error);
    return ok;
}

// ------------------------------------------------------------------ HTTP
int request(const std::string& method, const std::string& url, const std::vector<std::string>& headers,
            const std::string& body, std::string& answer, int timeoutSeconds) {
    @autoreleasepool {
        NSURL* address = [NSURL URLWithString:text(url)];
        if (address == nil) return 0;
        NSMutableURLRequest* request = [NSMutableURLRequest requestWithURL:address];
        request.HTTPMethod = text(method);
        request.timeoutInterval = timeoutSeconds;
        [request setValue:@"crimmusic-ios (https://github.com/tgs0180/crimmusic)" forHTTPHeaderField:@"User-Agent"];
        for (const std::string& header : headers) {
            std::size_t colon = header.find(": ");
            if (colon == std::string::npos) continue;
            [request setValue:text(header.substr(colon + 2)) forHTTPHeaderField:text(header.substr(0, colon))];
        }
        if (!body.empty()) request.HTTPBody = [NSData dataWithBytes:body.data() length:body.size()];

        // This always runs on a background thread, so waiting here is fine.
        __block int status = 0;
        __block NSData* data = nil;
        dispatch_semaphore_t finished = dispatch_semaphore_create(0);
        [[[NSURLSession sharedSession] dataTaskWithRequest:request completionHandler:^(NSData* received, NSURLResponse* response, NSError* error) {
            if (error == nil && [response isKindOfClass:[NSHTTPURLResponse class]]) {
                status = (int)((NSHTTPURLResponse*)response).statusCode;
                data = received;
            }
            dispatch_semaphore_signal(finished);
        }] resume];
        dispatch_semaphore_wait(finished, DISPATCH_TIME_FOREVER);
        if (data != nil) answer.assign(static_cast<const char*>(data.bytes), data.length);
        return status;
    }
}

}
