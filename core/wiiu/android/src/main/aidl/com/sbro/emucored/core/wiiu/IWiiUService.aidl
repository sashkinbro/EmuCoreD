// SPDX-License-Identifier: GPL-3.0-or-later
package com.sbro.emucored.core.wiiu;

import android.os.Bundle;
import android.view.Surface;
import com.sbro.emucored.core.wiiu.IWiiUCallback;

/** The app's hold on the core's process. */
interface IWiiUService {
    int processId();
    /** Names the folder with keys.txt, saves and packs. Answers with one of WiiUOpen. */
    int open(String userDirectory, boolean forGame);
    /** See WiiUTitleInfo. */
    Bundle probe(String path, boolean icon);

    oneway void start(String path, in String[] extraTitles, in String[] keys, in String[] values, boolean paused, IWiiUCallback callback);
    oneway void setPaused(boolean paused);
    /** Empty when the game was saved into the file, or put back from it. */
    String quickState(String path, boolean load);
    oneway void stop();
    /** A code of WiiUNative.option. */
    int setOption(String key, String value);
    boolean setSpeed(float speed);

    // These return once the old surface is free.
    void setTvSurface(in Surface surface, int width, int height);
    void setGamePadSurface(in Surface surface, int width, int height);
    oneway void setTvSize(int width, int height);
    oneway void setGamePadSize(int width, int height);

    // Input: whole states, never waiting for an answer.
    oneway void setPad(int player, int buttons, float leftX, float leftY, float rightX, float rightY);
    oneway void setTouch(float x, float y, boolean down);
    oneway void resetInput();
    oneway void setKeyboardText(String text, boolean done);
    oneway void cancelKeyboard();
}
