// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu;

/** From the core's process to the app. Never waits for the app. */
oneway interface IWiiUCallback {
    /** Empty: the game runs. Otherwise one of the codes in WiiUErrors. */
    void onStarted(String error);
    void onEvent(int type, int a, int b, String text);
    void onStats(long frames, double fps, int width, int height);
    /** The game has ended and its files are written. The process goes away next. */
    void onStopped();
}
