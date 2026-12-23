/*
 * MACDRV Cocoa initialization code
 *
 * Copyright 2011, 2012, 2013 Ken Thomases for CodeWeavers Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#import "config.h"
#import "macdrv.h"

#import <AppKit/AppKit.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <dlfcn.h>

#import "cocoa_app.h"

#pragma GCC diagnostic ignored "-Wdeclaration-after-statement"


/***********************************************************************
 *              set_display_name
 *
 * Set the name that is shown for this process in Activity Monitor and in the
 * Dock. There is no public function for it, so do nothing if it's missing.
 */
static void set_display_name(NSString* exe_name)
{
    CFTypeRef (*pLSGetCurrentApplicationASN)(void) = dlsym(RTLD_DEFAULT, "_LSGetCurrentApplicationASN");
    OSStatus (*pLSSetApplicationInformationItem)(int, CFTypeRef, CFStringRef, CFStringRef, CFDictionaryRef*) =
        dlsym(RTLD_DEFAULT, "_LSSetApplicationInformationItem");
    CFStringRef *pkLSDisplayNameKey = dlsym(RTLD_DEFAULT, "_kLSDisplayNameKey");
    const int current_session = -2;
    CFTypeRef asn;

    if (![exe_name length] || !pLSGetCurrentApplicationASN || !pLSSetApplicationInformationItem || !pkLSDisplayNameKey)
        return;
    if (!(asn = pLSGetCurrentApplicationASN())) return;
    pLSSetApplicationInformationItem(current_session, asn, *pkLSDisplayNameKey,
                                     (CFStringRef)[NSString stringWithFormat:@"Wine (%@)", exe_name], NULL);
}


/***********************************************************************
 *              run_cocoa_app
 *
 * Transforms the main thread from merely idling in its run loop to
 * being a Cocoa application running its event loop.
 *
 * This is called by a block performed on the main thread's run loop,
 * from a secondary thread by macdrv_start_cocoa_app().
 * This function communicates that it has successfully started the application
 * by signaling a dispatch_semaphore, passed in via the info parameter.
 *
 * This function never returns.  It's the new permanent home of the
 * main thread.
 */
static void run_cocoa_app(dispatch_semaphore_t sema, unsigned long long tickcount, uint64_t uptime_ns,
                          NSString* exe_name, BOOL* success)
{
    BOOL created_app = FALSE;

    @autoreleasepool
    {
        if (!NSApp)
        {
            [WineApplication sharedApplication];
            created_app = TRUE;
            set_display_name(exe_name);
        }

        if ([NSApp respondsToSelector:@selector(setWineController:)])
        {
            WineApplicationController* controller = [WineApplicationController sharedController];
            [NSApp setWineController:controller];
            [controller computeEventTimeAdjustmentFromTicks:tickcount uptime:uptime_ns];
            *success = YES;
        }

        dispatch_semaphore_signal(sema);
    }

    if (created_app && *success)
    {
        @autoreleasepool
        {
            /* Never returns */
            [NSApp run];
        }
    }
}


/***********************************************************************
 *              macdrv_start_cocoa_app
 *
 * Tells the main thread to transform itself into a Cocoa application.
 *
 * Returns true on success, false on failure.
 */
bool macdrv_start_cocoa_app(unsigned long long tickcount, const UniChar* exe_name, size_t exe_name_len)
{
@autoreleasepool
{
    bool ret = false;
    uint64_t uptime_mach = mach_absolute_time(), uptime_ns;
    mach_timebase_info_data_t mach_timebase;
    dispatch_semaphore_t sema;
    __block BOOL success = NO;
    NSString* name = [NSString stringWithCharacters:exe_name length:exe_name_len];

    /* Make sure Cocoa is in multi-threading mode by detaching a
       do-nothing thread. */
    [NSThread detachNewThreadSelector:@selector(self)
                             toTarget:[NSThread class]
                           withObject:nil];

    sema = dispatch_semaphore_create(0);

    mach_timebase_info(&mach_timebase);
    uptime_ns = uptime_mach * mach_timebase.numer / mach_timebase.denom;

    if (sema)
    {
        CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopCommonModes, ^{
            run_cocoa_app(sema, tickcount, uptime_ns, name, &success);
        });
        CFRunLoopWakeUp(CFRunLoopGetMain());

        if (!dispatch_semaphore_wait(sema,
                                     dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)))
            ret = success;
    }

    dispatch_release(sema);
    return ret;
}
}
