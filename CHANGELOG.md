# Changelog

## [0.12.0]

- Adopt unified `NATIVE-PINS.json` v2 schema (`schemaVersion: 2`, `wrapper: "ue"`, `host.unreal: "5.8"`) aligned with `nuxie-ios` `0.12.0` (`d1899937186b4b0d58c6814440e7bcc92d863854`) and `nuxie-android` `0.12.0` (`7365977f6d060f74150edada867d5fd14ce03025`).
- Migrate iOS (`ThirdParty/IOS/Sources/NuxieUnrealBridge/NuxStandaloneBridge.swift`) and Android (`ThirdParty/Android/bridge/src/main/kotlin/ai/nuxie/unreal/NuxStandaloneBridge.kt`) standalone bridges to thin adapters over the shared native `NuxStandaloneBridgeCore` and `NuxBridgeWire`.
- Replace legacy Web Breakout / `WebCheckoutRouting` APIs with generic Web Surface Sessions (`FNuxieWebSessionRequest`, `FNuxieWebSession`, `FNuxieWebSessionStatus`, `ENuxieWebReturnMode`, `ENuxieWebSessionLifecycleStatus`, `PrepareWebSession`, `OpenWebSession`, `OpenPreparedWebSession`, `GetWebSessionStatus`, `ReconcilePendingWebSession`) and updated `FNuxieWebClaimRedemptionResult` return/state fields.
- Add `Diagnose()` (`FNuxieDiagnostics`) to `UNuxieSubsystem` and `UNuxSubsystem` for Blueprint and C++ runtime/bridge inspection.
- Add cross-wrapper wire conformance tests covering `nux-bridge-conformance.json` vectors across Swift, Kotlin, and Unreal C++ tests.

## [0.11.0]

- Reset pre-1.0 wrapper version to `0.11.0` aligned with `nuxie-ios` `0.11.0` (`7366c7cac09ba0b0cade666b357fb02a5bb356c0`) and `nuxie-android` `0.11.0` (`bc7cadb0c93dc22c326ee4acdaa864326af1ca95`).
- Cut over native runtime artifacts from `NuxieRuntime` to `Nux` + `NuxMachine` (`NuxC`, `NuxMachineC`) and `NUX_RUNTIME_USE_LOCAL=0` / `NUX_MACHINE_USE_LOCAL=0` preparation.
- Cut over iOS/Android bridges and Unreal C++/Blueprint APIs to Sync engine parity:
  - Replace `ConsumeFeature` (`FNuxieFeatureCommand` / `FNuxieUsageReceipt`) with `SpendFeature` (`FNuxieSpendCommand` / `FNuxieSpendResult`).
  - Update `FNuxieFeatureAccess` (`FeatureId`, `bAllowed`, `bIsMetered`, `bUnlimited`, integer `Balance`, `EndsAtMs`, `StaleAtMs`) and `FNuxieFeatureQuery` (`RequiredBalance`, `bRefresh`).
  - Add `RefreshFeatures`, `Navigate`, and `FNuxieOptions.bExperiencesEnabled` / `UNuxieSettings.bExperiencesEnabled`.
  - Make `FNuxieStoreProduct.PlacementId` optional (`bHasPlacementId`) and remove `JourneyId` from `FNuxieExperienceContext`.
  - Remove retired `SetLocale`, `OnActivity` / `FNuxieActivity`, `ENuxieFeatureType`, `ENuxieFeaturePolicy`, and `EntityId`.

## 1.0.0

First public stable release of the Nuxie Unreal Engine SDK for iOS and Android.
