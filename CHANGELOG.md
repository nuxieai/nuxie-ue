# Changelog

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
