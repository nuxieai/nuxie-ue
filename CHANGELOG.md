# Changelog

## 0.18.0

- Pin native SDKs to `nuxie-ios` `0.18.0` (`793ca4daec7762de51340d12e3a9f39d74137728`) and `nuxie-android` `0.18.0` (`b754d0be31d749d138027f51931a482930e5432e`), advancing the embedded runtime to `nux` `0.20.0` (`nux-apple-v0.20.0` / `nux-android-v0.20.0`, `26d4eb69370589345adfd748b0766772d41bbe01`).
- Inherit native `0.18.0` updates: TalkBack semantic accessibility for engine-drawn Android Experiences, live-synthesized Luau audio (`Audio.start(...)`) on Android via AAudio/AudioTrack, Wave A `passiveStoreSync` coexistence & Wave E sync migration directives, and `nux` `0.20.0` rendering/Primer improvements from the pinned native SDKs.

## 0.17.0

- Pin native SDKs to `nuxie-ios` `0.17.0` (`a1f1b651e87fc5359ae095d2613b06e14ead2bc4`) and `nuxie-android` `0.17.0` (`691dc594c63e2cdbc14d55647574a49a57aea374`), advancing the embedded runtime to `nux` `0.19.0` (`nux-apple-v0.19.0` / `nux-android-v0.19.0`, `ff814b3301eff225168321ec459d9e501bcb3a19`).
- **Breaking standalone bundle & wire format change (`PRMP` v37 → v44, wire v7 → v8 floor):** Embedded native runtimes now enforce a strict `PRMP` v44 / wire v8 floor matching `nux v0.19.0` (named slots & `has_slot`, `match` variant destructuring, resource `retry`, `append` list mutations, anchored overlays & declarative focus). Rebuild standalone `.nux` bundles with a PRMP v44-compatible `nux` compiler (`0.19.0+`), re-sign signed bundles, and bump the bundle `version` when anti-rollback protection is enabled.
- Inherit native Wave 6B anchored overlay hit-test yielding / declarative focus & blur plumbing, native presentation settlement (`nux_machine_presentation_settled`), iOS store ownership recovery fix, and Android custom-data SQLite resilience fixes from the pinned native SDKs.

## 0.16.0

- Pin native SDKs to `nuxie-ios` `0.16.0` (`2f59535ac2a631735a2bf490333f3da97afb5c7b`) and `nuxie-android` `0.16.0` (`69c6ac7827a9de7d72d0bd338c002b9dc53fd981`), bundling embedded Nux `0.18.0` (`nux-apple-v0.18.0` / `nux-android-v0.18.0`, `f8ddd659a0dbf21eb2e18356ce8a972ceed98eec`).
- **Breaking standalone bundle format change (`PRMP` v36 → v37, wire v7 floor):** Embedded native runtimes now enforce a strict `PRMP` v37 / wire v7 floor matching `nux v0.18.0`. Rebuild standalone `.nux` bundles with a PRMP v37-compatible `nux` compiler (`0.18.0+`), re-sign signed bundles, and bump the bundle `version` when anti-rollback protection is enabled.
- Inherit preview `Show` sync ordering and smooth live-swap fixes, native runtime support for SDK custom data (`sdk_public_read`, `GET /v1/custom-data`) and signed customer identity proofs, and iOS Scene3d/Luau audio and `NuxMachine` component/transition improvements from the pinned native SDKs.
- CI and build improvements: reuse validated native SDK bundles across protected CI and release jobs, validate exact build variants when reusing prepared directories, and recognize Android producer locks in populated Maven outputs.

## 0.15.0

- Pin native SDKs to `nuxie-ios` `0.15.0` (`e66aa593a13edb5033c68f7c0112d588ac16ce79`) and `nuxie-android` `0.15.0` (`e8edf8b787b6bdf921ddc78054feffdd58da9a65`), retaining embedded Nux `0.17.0` (`nux-apple-v0.17.0` / `nux-android-v0.17.0`, C-API ABI v5, `PRMP` v36).
- Inherit Host-App QR preview link support, retirement of `NuxieRuntimeMode.staging` / `pk_draft`, and Android API 23–25 dialog navigation bar scrim fixes from the pinned native SDKs.
- Adapt iOS (`NuxieUnrealBridge.swift`) and Android (`NuxieUnrealRuntime.kt`) deep-link handlers for the native `NuxieDeepLinkResult` return type and route Android `redeemWebClaimUrl` through `Nuxie.redeemWebClaim(Uri, ...)`.

## 0.14.0

- Pin native SDKs to `nuxie-ios` `0.14.0` (`12540acde66275422ecb6579f76e158bf3fa1143`) and `nuxie-android` `0.14.0` (`820f6f6f3c6879dcaff7d1753b6d79324a79ec87`), bundling embedded Nux `0.17.0` (`nux-apple-v0.17.0` / `nux-android-v0.17.0`, `a9f419961e97c3181dd49ce5e6e725c03d7400d9`, C-API ABI v5) with zero legacy `.riv` runtime code.
- **Breaking standalone bundle format change (`PRMP` v35 → v36):** Embedded native runtimes now enforce a strict `PRMP` v36 floor. Rebuild standalone `.nux` bundles with a PRMP v36-compatible `nux` compiler (`0.17.0+`), re-sign signed bundles, and bump the bundle `version` when anti-rollback protection is enabled.
- Inherit Primer root `status-bar`/`home-bar` appearance wiring and `pk_draft` staging key / W25 `PreviewSession` redemption support from the pinned native SDKs.

## 0.13.0

- Pin native SDKs to `nuxie-ios` `0.13.0` (`0617d83b8e8e8c7eac2095e1a2da0c2b13d4db2a`) and `nuxie-android` `0.13.0` (`da04c2d15ba0881372da40c0200cc5176ecd219a`), bundling embedded Nux `0.16.0` (`PRMP` v35) with Core Haptics / Android vibrator playback, expanded permission/health/auth/system adapters, and unified `Nux.xcframework` (`NuxC` + `NuxMachineC`) native artifact packaging.
- **Breaking standalone bundle format change (`PRMP` v30 → v35):** Embedded native runtimes now enforce a `PRMP` v35 floor. Rebuild standalone `.nux` bundles with a PRMP v35-compatible `nux` compiler (`0.16.0+`), re-sign signed bundles, and bump the bundle `version` when anti-rollback protection is enabled.
- Link `CoreHaptics` in `Source/Nuxie/Nuxie.Build.cs` for iOS builds.
- Add WebFunnel claim URL/token redemption, failure event delivery, and web surface session lifecycle hardening across Unreal C++, Blueprint, Swift, and Kotlin bridges.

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
