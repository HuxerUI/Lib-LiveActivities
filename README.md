# Lib-LiveActivities

Lib-LiveActivities is a C++ library for showing ongoing task progress in [HuxerUI](https://github.com/HuxerUI/HuxerUI)
applications. It uses ActivityKit on iOS and Live Updates or standard notifications on Android. Tapping a
presentation opens the associated task through HuxerUI application activation.

## Integration

Use CMake 3.20 or later and HuxerUI 0.5.5 or a compatible SDK. Load the SDK with
`find_package(HuxerUI CONFIG REQUIRED)`. After creating your application target, add one of the
following declarations and replace `my_app` with your target name.

### Git tag

Set `LIB_LIVEACTIVITIES_TAG` to a tag that contains the library. Pass the plain Git tag name through
the CMake cache or set it in your project.

```cmake
huxerui_use_library(my_app
    TARGET HuxerUI::LiveActivities
    URL "https://github.com/HuxerUI/Lib-LiveActivities.git"
    TAG "${LIB_LIVEACTIVITIES_TAG}"
)
```

### Git commit

Set `LIB_LIVEACTIVITIES_COMMIT` to the full 40-character Git SHA of the revision to pin.

```cmake
huxerui_use_library(my_app
    TARGET HuxerUI::LiveActivities
    URL "https://github.com/HuxerUI/Lib-LiveActivities.git"
    COMMIT "${LIB_LIVEACTIVITIES_COMMIT}"
)
```

Include [`<huxerui/liveactivities.h>`](include/huxerui/liveactivities.h) and use the
`huxerui::liveactivities` namespace. mcpp consumers using C++ modules can write `import LiveActivities;`.

## Quick start

Register `liveactivities::Install` once in `AppOptions::application_hooks`. Start the activity from an
application-thread task after configuring the platform shell. This example uses the application task scope so
the request can outlive the window.

```cpp
#include <huxerui/huxerui.h>
#include <huxerui/liveactivities.h>

using namespace huxerui;
using namespace std::chrono_literals;
namespace activities = huxerui::liveactivities;

View App() {
    const auto tasks = UseApplicationTaskScope();
    const auto feedback = UseState(std::string{});

    return Column {
        Button("Track delivery").OnClick([tasks, feedback] {
            tasks.Launch([feedback]() -> Task<void> {
                const auto result = co_await activities::StartAsync({
                    .identifier = "delivery:D-1042",
                    .activation_url = Uri{"huxerui-delivery-demo://orders/D-1042"},
                    .content = {
                        .title = "Noodle delivery",
                        .stage = "Preparing your order",
                        .progress_percent = 15,
                        .estimated_completion = std::chrono::system_clock::now() + 18min,
                    },
                });

                if (result.status == activities::Status::Accepted) {
                    feedback = std::string{"Delivery activity submitted"};
                } else if (result.status == activities::Status::AlreadyActive) {
                    feedback = std::string{"Delivery activity already active"};
                } else {
                    feedback = std::string{"Could not start the delivery activity"};
                }
            });
        }),
        Text(static_cast<const std::string&>(feedback)),
    };
}

const Application application{App, {.application_hooks = {activities::Install}}};
```

When the courier picks up the order, await `UpdateAsync` with the same identifier and a complete replacement
snapshot. After delivery, await `EndAsync` with that identifier. Keep the identifier with the task's business
data so the app can reconcile outstanding presentations after restart.

```cpp
Task<activities::SubmissionResult> CourierDispatchedAsync() {
    return activities::UpdateAsync("delivery:D-1042", {
        .title = "Noodle delivery",
        .stage = "Courier on the way",
        .progress_percent = 65,
        .estimated_completion = std::chrono::system_clock::now() + 8min,
    });
}

Task<activities::Status> DeliveryCompletedAsync() {
    return activities::EndAsync("delivery:D-1042");
}
```

An accepted result means submission completed without a reported error. On a successful start or update,
`requested_presentation` reports the requested display type. The system chooses where the activity appears.
Use `stale_at` for the snapshot's freshness deadline and `estimated_completion` for the task's ETA.

Handle `UrlActivation` from both `UseApplication().StartupActivation()` and
`ApplicationContext::OnActivation()`. Validate the route and the current user's access to the task before
opening its details. The [delivery preview](examples/preview/src/app.cpp) shows both activation paths.

## Platform support

| Platform | Presentation |
| --- | --- |
| iOS 16.2 and later | ActivityKit on the Lock Screen and, on supported devices, Dynamic Island. |
| Android 16 and later | Live Updates when promotion is available, with a standard notification fallback. |
| Android API 23–35 | Standard notification with the same update, cancellation, and tap routing. |
| Other platforms and older iOS versions | Operations return `Status::Unavailable`. |

### iOS setup

- Set `NSSupportsLiveActivities` in the application Info.plist and register the URL scheme used by
  `ActivityRequest::activation_url`.
- Add and embed an app-owned Widget Extension. The HuxerUI iOS shell links the `LiveActivities` Swift product
  into the app. Link the `LiveActivitiesAttributes` product to the extension and use
  `ActivityConfiguration(for: LiveActivityAttributes.self)`.
- Apply `widgetURL(context.attributes.activationURL)` to the Lock Screen view and the Dynamic Island
  configuration. Start activities while the app is in the foreground.

The [preview widget](examples/preview/platform/ios/DeliveryWidget/DeliveryWidget.swift) implements both
presentations. [Apple ActivityKit documentation](https://developer.apple.com/documentation/activitykit/displaying-live-data-with-live-activities)

### Android setup

- Build the Android shell with compile SDK 36. Create a notification channel on API 26 and later and supply
  the application metadata keys `org.huxerui.local_notification.channel_id` and
  `org.huxerui.local_notification.small_icon`. Use Low importance or higher for promotion eligibility.
- Declare `android.permission.POST_NOTIFICATIONS` and request authorization on Android 13 and later through
  `UseApplication().LocalNotifications().RequestAuthorizationAsync()`. The library manifest declares
  `POST_PROMOTED_NOTIFICATIONS` and registers the dismissal receiver.
- Use a launcher Activity that forwards HuxerUI application activation. The Live Update and its fallback
  share a notification identity and use the same task URL.

ColorOS devices use the standard Android path. Fluid Cloud presentation depends on the device build and settings.
[Preview manifest](examples/preview/platform/android/app/src/main/AndroidManifest.xml) · [Android Live Updates](https://developer.android.com/develop/ui/views/notifications/live-update)

## Preview

The [delivery preview](examples/preview) provides two independent orders. Start either activity, update its stage
and ETA, tap its system presentation to return to the order, and mark the order delivered to end the activity.

## License

Lib-LiveActivities is distributed under the [MIT License](LICENSE).
