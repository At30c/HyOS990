# Home and Recents gestures in HyperOS

The device was in gesture mode, with `navigation_mode=2` and
`force_fsg_nav_bar=1`. The default launcher was `com.miui.home`. The
SystemUI dump showed `mBound=false` and a Quickstep intent pointing to
`com.android.launcher3`, a package absent from the device.

The `cmd overlay lookup` query confirmed that `config_recentsComponentName`
came from the framework and pointed to Launcher3's Recents activity.
`MiuiHomeLauncherResOverlay.apk` exists in Product and requires
`ro.miui.product.home=com.miui.home` in its manifest. The property was
empty and the overlay package did not appear in the Overlay Manager list.
The activity `com.miui.home/.recents.RecentsActivity` and the service
`com.rust.hyper_launcher.recents.TouchInteractionService` resolve in the
Package Manager.

The module `product/HyperOS launcher navigation` sets that property
for both targets. After installing the new Product, check the activation
of `android.miui.home.launcher.res`, the resolution of the resource to
`com.miui.home`, the Quickstep binding and both gestures in an app.
The functional result still needs to be validated on the device.
