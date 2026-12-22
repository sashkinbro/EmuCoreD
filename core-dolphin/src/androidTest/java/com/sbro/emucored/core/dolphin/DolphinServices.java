// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.dolphin;
final class DolphinServices {
    public static int sampleRate() { return 48000; }
    public static int framesPerBuffer() { return 256; }
    public static boolean hasMicrophonePermission() { return false; }
    public static void requestMicrophonePermission() {}
    // JNI_OnLoad resolves all of these; the tests use plain files, never content URIs.
    public static int openContentFd(String uri, String mode) { return -1; }
    public static long contentSizeAndIsDirectory(String uri) { return -1L; }
    public static String contentDisplayName(String uri) { return null; }
    public static boolean deleteContent(String uri) { return false; }
}
