// SPDX-License-Identifier: MIT
package org.oriel.a2core;

import android.app.Activity;
import android.os.Bundle;
import android.widget.TextView;

import org.oriel.core.CoreHost;

/** THROWAWAY: a dummy Activity. Starts the core and shows its state; "--ez finish true" removes the task (swipe-away proxy). */
public class HarnessActivity extends Activity {
    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        TextView tv = new TextView(this);
        tv.setText("Oriel A2 core harness");
        setContentView(tv);
        CoreHost.addListener(new CoreHost.Listener() {
            @Override public void onCoreReady() { tv.setText("core READY after " + CoreHost.readyAfterMs() + " ms"); android.util.Log.i("ORIELA2C", "activity: core ready"); }
            @Override public void onCoreFailed(String r) { tv.setText("core FAILED: " + r); }
        });
        CoreHost.ensureStarted(this);
        if (getIntent().getBooleanExtra("finish", false)) {
            tv.postDelayed(() -> { android.util.Log.i("ORIELA2C", "activity: finishAndRemoveTask"); finishAndRemoveTask(); }, 6000);
        }
    }
}
