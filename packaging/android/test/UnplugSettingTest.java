// SPDX-License-Identifier: MIT
// Desktop test of UnplugSetting. Run: packaging/android/test/run.sh
package org.oriel;

public class UnplugSettingTest {
    static int failures;
    static void check(boolean ok, String what) { if (!ok) { failures++; System.err.println("FAIL: " + what); } }

    public static void main(String[] a) {
        UnplugSetting.resetForTest();
        check(UnplugSetting.get(), "on by default");
        check(!UnplugSetting.set(true), "setting the same value reports no change");
        check(UnplugSetting.set(false) && !UnplugSetting.get(), "turned off");
        check(!UnplugSetting.set(false), "off again, no change");
        check(UnplugSetting.set(true) && UnplugSetting.get(), "turned on again");
        if (failures > 0) { System.err.println(failures + " failure(s)"); System.exit(1); }
        System.out.println("UnplugSettingTest ok");
    }
}
