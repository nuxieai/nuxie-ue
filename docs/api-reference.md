# Public API

Include `NuxieSubsystem.h` and obtain the subsystem from your `UGameInstance`. All methods and delegates are game-thread APIs.

| Method | Completion | Inputs |
| --- | --- | --- |
| Configure | FNuxieCompletion | FNuxieOptions |
| Shutdown | FNuxieCompletion | None |
| Identify | FNuxieCompletion | CustomerId, FNuxieIdentityOptions |
| Reset | FNuxieCompletion | None |
| GetIdentity | FNuxieIdentityCompletion | None |
| CheckFeature | FNuxieFeatureCompletion | FeatureId, FNuxieFeatureQuery |
| SpendFeature | FNuxieSpendCompletion | FeatureId, FNuxieSpendCommand |
| RefreshFeatures | FNuxieRefreshFeaturesCompletion | None |
| Trigger | FNuxieCompletion | EventName, FNuxieProperties |
| Dismiss | FNuxieCompletion | None |
| Navigate | FNuxieNavigateCompletion | Url |
| CanHandleWebClaimUrl | FNuxieWebClaimCheckCompletion | Url, ClaimQueryParameter (safe before Configure) |
| HandleDeepLink | FNuxieOptionalWebClaimCompletion | Url, ClaimQueryParameter |
| HandleIntent | FNuxieOptionalWebClaimCompletion | ClaimQueryParameter (Android launch/resume Intent; empty on iOS) |
| RedeemWebClaimUrl | FNuxieWebClaimCompletion | Url, ClaimQueryParameter |
| RedeemWebClaimToken | FNuxieWebClaimCompletion | Token |
| PrepareWebSession | FNuxieWebSessionCompletion | FNuxieWebSessionRequest |
| OpenWebSession | FNuxieWebSessionCompletion / FNuxieCompletion | FNuxieWebSessionRequest or prepared FNuxieWebSession (`OpenPreparedWebSession` in Blueprint) |
| GetWebSessionStatus | FNuxieWebSessionStatusCompletion | SessionId |
| ReconcilePendingWebSession | FNuxieCompletion | None |

Each async Blueprint node has typed Success and Failure delegates. The C++ completion types use Unreal `TDelegate` and support `CreateWeakLambda`.

`Observe Nuxie Feature(FeatureId)` returns a cancellable observer and typed `StateChanged` events, including readiness, missing access, customer, generation and revision. Bind before activation; cancel on widget destruction. Subsystem teardown cancels it automatically.

Synchronous reads: `GetStatus`, `Diagnose`, `GetFeatureSnapshot`, `GetFeatureState`.

Events: `OnStatusChanged`, `OnIdentityChanged`, `OnFeaturesChanged`, `OnAppAction`, `OnWebClaimRedeemed`, `OnWebClaimFailed`, `OnError`.

Structured Web2App and Web Surface Session errors populate `FNuxieError::bIsWebFunnelError`, `StatusCode`, `ManageUrl`, `RetryAfterMs`, and `bIsRetryable`.

Input values are separate from native scalar results. `FNuxieProperties` supports nested portable JSON. Native app-action payload maps use `FNuxieScalar`, whose tagged Integer field is a full int64.

The canonical fields, presence flags, and Blueprint metadata are in `Source/Nuxie/Public/NuxieTypes.h`. The [README](../README.md) explains their lifecycle and gameplay semantics.

`FNuxieProperties::WithString`, `WithBool`, `WithInteger`, `WithNumber`, `WithNull`, `WithObject`, and `WithArray` mutate only on success. Each returns `bool` and writes `FString& Error`. Blueprint uses `MakeProperties`, typed value constructors (including fallible `IntegerValue` and `NumberValue`), then `WithProperty`. Integer inputs are checked before conversion and must lie in ±9,007,199,254,740,991. `TryParse` accepts an object; `FNuxieJsonValue::TryParse` also accepts a scalar or array.

At most 64 ordinary requests can be admitted concurrently. Checkout completions and lifecycle cleanup have reserved capacity. Excess ordinary requests report `Overloaded`; a rejected identity change preserves the current Ready session. `OnError(Overloaded)` also reports an observational event buffer overflow. After successful shutdown, old native reservations are retired and late replies cannot enter the replacement session.
