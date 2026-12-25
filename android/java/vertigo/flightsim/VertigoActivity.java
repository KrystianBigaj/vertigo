/*
    OpenGL port of the Vertigo flight simulator.
    What the game needs from Android that only Java can do. Everything else is
    in VERTIGO/platform/plat_android.c.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

package vertigo.flightsim;

import android.app.NativeActivity;
import android.content.Intent;
import android.graphics.Rect;
import android.hardware.display.DisplayManager;
import android.media.AudioManager;
import android.os.Build;
import android.os.Bundle;
import android.view.Display;
import android.view.DisplayCutout;
import android.view.RoundedCorner;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.Toast;
import android.window.OnBackInvokedDispatcher;

import java.util.Collections;

public class VertigoActivity extends NativeActivity implements DisplayManager.DisplayListener {

  static {
    // NativeActivity loads it too, but would not find the native methods below
    System.loadLibrary("vertigo");
  }

  private static native void backPressed();
  private static native void displayChanged(int left, int top, int right, int bottom,
                                            int rotation, float refreshRate);

  @Override
  protected void onCreate(Bundle savedState) {
    super.onCreate(null);
    setVolumeControlStream(AudioManager.STREAM_MUSIC);

    Window window = getWindow();
    WindowManager.LayoutParams params = window.getAttributes();
    params.preferredRefreshRate = 60;     // More would only cost power: see limit_frame_rate()
    if (Build.VERSION.SDK_INT >= 30)
      params.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
    else if (Build.VERSION.SDK_INT >= 28)
      params.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
    window.setAttributes(params);

    View decor = window.getDecorView();
    decor.setOnApplyWindowInsetsListener((view, insets) -> {
      reportDisplay(insets);
      return view.onApplyWindowInsets(insets);
    });
    if (Build.VERSION.SDK_INT >= 29) {
      // A thumb that comes from the edge is on its way to the throttle, and does not mean "back"
      decor.addOnLayoutChangeListener((view, left, top, right, bottom, l, t, r, b) ->
          view.setSystemGestureExclusionRects(
              Collections.singletonList(new Rect(0, 0, right - left, bottom - top))));
    }
    if (Build.VERSION.SDK_INT >= 33)
      getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
          OnBackInvokedDispatcher.PRIORITY_DEFAULT, VertigoActivity::backPressed);

    getSystemService(DisplayManager.class).registerDisplayListener(this, null);
  }

  @Override
  protected void onDestroy() {
    getSystemService(DisplayManager.class).unregisterDisplayListener(this);
    // A few changes, such as another color theme, replace the activity in spite of
    // configChanges in the manifest. The game cannot move over to the new one, and
    // ends with the old. This brings it back, instead of leaving the player outside.
    if (isChangingConfigurations()) restart();
    super.onDestroy();
  }

  @Override
  public void onWindowFocusChanged(boolean hasFocus) {
    super.onWindowFocusChanged(hasFocus);
    if (hasFocus) hideSystemBars();
  }

  @SuppressWarnings("deprecation")
  private void hideSystemBars() {
    View decor = getWindow().getDecorView();
    if (Build.VERSION.SDK_INT >= 30) {
      WindowInsetsController controller = decor.getWindowInsetsController();
      getWindow().setDecorFitsSystemWindows(false);
      if (controller == null) return;
      controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
      controller.hide(WindowInsets.Type.systemBars());
    }
    else decor.setSystemUiVisibility(
        View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_FULLSCREEN |
        View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_LAYOUT_STABLE |
        View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
  }

  /** Tells the game which part of the screen is good for buttons, and how the screen is turned. */
  @SuppressWarnings("deprecation")
  private void reportDisplay(WindowInsets insets) {
    int left = 0, top = 0, right = 0, bottom = 0;
    Display display = getWindowManager().getDefaultDisplay();

    if (insets != null && Build.VERSION.SDK_INT >= 28) {
      DisplayCutout cutout = insets.getDisplayCutout();
      if (cutout != null) {
        left = cutout.getSafeInsetLeft();
        top = cutout.getSafeInsetTop();
        right = cutout.getSafeInsetRight();
        bottom = cutout.getSafeInsetBottom();
      }
    }
    if (insets != null && Build.VERSION.SDK_INT >= 31) {
      // The corner of a button this far from both edges just touches the round corner
      int radius = 0;
      for (int i = RoundedCorner.POSITION_TOP_LEFT; i <= RoundedCorner.POSITION_BOTTOM_LEFT; i++) {
        RoundedCorner corner = insets.getRoundedCorner(i);
        if (corner != null) radius = Math.max(radius, corner.getRadius());
      }
      int margin = (int) (radius * 0.3f);
      left = Math.max(left, margin);
      top = Math.max(top, margin);
      right = Math.max(right, margin);
      bottom = Math.max(bottom, margin);
    }
    displayChanged(left, top, right, bottom, display.getRotation(), display.getRefreshRate());
  }

  // The picture can be turned by half a circle, which changes nothing else
  @Override
  public void onDisplayChanged(int id) {
    reportDisplay(getWindow().getDecorView().getRootWindowInsets());
  }

  @Override
  public void onDisplayAdded(int id) {
  }

  @Override
  public void onDisplayRemoved(int id) {
  }

  // The game calls the methods below from its own thread

  void showMessage(String text) {
    runOnUiThread(() -> Toast.makeText(this, text, Toast.LENGTH_LONG).show());
  }

  void leaveToBackground() {
    runOnUiThread(() -> moveTaskToBack(true));
  }

  void quit() {
    runOnUiThread(this::finishAndRemoveTask);
  }

  // The game ends the process afterwards, and Android begins a new one for the activity
  void restart() {
    startActivity(Intent.makeRestartActivityTask(getComponentName()));
  }
}
