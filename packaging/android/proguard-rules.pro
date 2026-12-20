# SPDX-License-Identifier: MIT
# R8 / ProGuard rules for the release build (only applied when ORIEL_MINIFY=1, see build.gradle).
# Media3 ships its own consumer rules inside the AARs; these cover what only this app knows.

# Everything in org.oriel is reached by name: manifest components (services, providers, jobs), JNI registerNatives on
# org/oriel/NativeBridge and org/oriel/auto/CoreBridge, and static calls from C++ through QJniObject by class and method name.
-keep class org.oriel.** { *; }
-keepclasseswithmembernames class * { native <methods>; }

# Qt for Android: the Java side is looked up from libQt6Core and the plugins (JNI by name and reflection).
-keep class org.qtproject.qt.android.** { *; }
-keep class org.qtproject.qt.android.bindings.** { *; }
-dontwarn org.qtproject.qt.android.**

# Media3 service and session classes the manifest and the MediaLibraryService bind action name.
-keep class androidx.media3.session.MediaLibraryService { *; }
-keep class androidx.media3.session.MediaSessionService { *; }
-keep class androidx.media3.session.MediaBrowserServiceCompat { *; }
-keep class androidx.media3.session.MediaLibraryService$* { *; }

# Stack traces in the shared log stay readable.
-keepattributes SourceFile,LineNumberTable,*Annotation*,Signature,InnerClasses,EnclosingMethod
