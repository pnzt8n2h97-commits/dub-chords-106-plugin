// iCloud Drive files on Apple devices (24 Dec 2026): every read / write goes through NSFileCoordinator, so iCloud never sees a half-written file. No ARC, like JUCE.
#import <Foundation/Foundation.h>
#include "CloudSync.h"
#include <pwd.h>
#include <unistd.h>

#if JUCE_IOS
namespace juce { void* getURLBookmark (URL&); }
#endif

namespace Cloud
{
    static NSString* ns (const juce::String& s) { return [NSString stringWithUTF8String: s.toRawUTF8()]; }

    bool readFile (const juce::File& f, juce::MemoryBlock& b)
    {
        @autoreleasepool
        {
            __block bool ok = false; auto* out = &b; NSError* e = nil;
            [[[[NSFileCoordinator alloc] initWithFilePresenter: nil] autorelease] coordinateReadingItemAtURL: [NSURL fileURLWithPath: ns (f.getFullPathName())] options: NSFileCoordinatorReadingWithoutChanges error: &e byAccessor: ^(NSURL* u)
                { if (NSData* d = [NSData dataWithContentsOfURL: u]) { out->replaceAll (d.bytes, d.length); ok = true; } }];
            return ok;
        }
    }

    bool writeFile (const juce::File& f, const juce::MemoryBlock& b)
    {
        @autoreleasepool
        {
            __block bool ok = false; NSError* e = nil; NSData* d = [NSData dataWithBytes: b.getData() length: b.getSize()];
            [[[[NSFileCoordinator alloc] initWithFilePresenter: nil] autorelease] coordinateWritingItemAtURL: [NSURL fileURLWithPath: ns (f.getFullPathName())] options: NSFileCoordinatorWritingForReplacing error: &e byAccessor: ^(NSURL* u)
                { ok = [d writeToURL: u options: NSDataWritingAtomic error: nil]; }];
            return ok;
        }
    }

    juce::File realHome()
    {
        if (auto* p = getpwuid (getuid())) if (p->pw_dir != nullptr) return juce::File (juce::String::fromUTF8 (p->pw_dir));
        return juce::File::getSpecialLocation (juce::File::userHomeDirectory);
    }

    juce::String bookmarkOf (const juce::URL& url)
    {
       #if JUCE_IOS
        auto u = url; NSData* d = (NSData*) juce::getURLBookmark (u);
        return d == nil ? juce::String() : juce::Base64::toBase64 (d.bytes, d.length);
       #else
        juce::ignoreUnused (url); return {};
       #endif
    }

    Access::Access (const juce::String& bookmark)
    {
        juce::MemoryOutputStream raw; if (bookmark.isEmpty() || ! juce::Base64::convertFromBase64 (raw, bookmark)) return;
        @autoreleasepool
        {
            BOOL stale = NO; NSURL* u = [NSURL URLByResolvingBookmarkData: [NSData dataWithBytes: raw.getData() length: raw.getDataSize()] options: 0 relativeToURL: nil bookmarkDataIsStale: &stale error: nil];
            if (u == nil || ! [u startAccessingSecurityScopedResource]) return;
            url = [u retain]; dir = juce::File (juce::String::fromUTF8 ([[u path] UTF8String]));
        }
    }
    Access::~Access() { if (url != nullptr) { [(NSURL*) url stopAccessingSecurityScopedResource]; [(NSURL*) url release]; } }

    void fetch (const juce::File& dir)
    {
        @autoreleasepool
        {
            auto* fm = [NSFileManager defaultManager];
            for (NSURL* u in [fm contentsOfDirectoryAtURL: [NSURL fileURLWithPath: ns (dir.getFullPathName())] includingPropertiesForKeys: nil options: 0 error: nil])
                if ([[u lastPathComponent] hasSuffix: @".icloud"]) [fm startDownloadingUbiquitousItemAtURL: u error: nil];      // arrives before a later look
        }
    }
}
