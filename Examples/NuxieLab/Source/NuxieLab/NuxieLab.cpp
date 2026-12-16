#include "NuxieLab.h"
#include "NuxieSettings.h"
#include "UObject/UObjectGlobals.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/SafeZone.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Kismet/GameplayStatics.h"
#include "Modules/ModuleManager.h"
#include "Misc/Guid.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Serialization/JsonSerializer.h"
#if PLATFORM_ANDROID
extern FString GInternalFilePath;
#endif
IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, NuxieLab, "NuxieLab");
namespace {
FString LabDirectory() {
#if PLATFORM_ANDROID
  return GInternalFilePath / TEXT("NuxieLab");
#else
  return FPaths::ProjectSavedDir() / TEXT("NuxieLab");
#endif
}
#if UE_BUILD_DEVELOPMENT
// Opt-in protocol probes exercise controller outcomes, not store verification.
FString ExternalProbeOutcome(const TCHAR* Field) {
  FString Json, Outcome; TSharedPtr<FJsonObject> Settings;
  if (FFileHelper::LoadFileToString(Json, *(LabDirectory() / TEXT("auto.json"))) &&
      FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Settings) && Settings) {
    Settings->TryGetStringField(Field, Outcome);
  }
  return Outcome;
}
void SaveExternalProbe(const TSharedRef<FJsonObject>& Report) {
  Report->SetStringField(TEXT("timestamp"), FDateTime::UtcNow().ToIso8601());
  Report->SetBoolField(TEXT("simulatedControllerOutcome"), true);
  FString Json; FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Json));
  const FString Directory = LabDirectory();
  IFileManager::Get().MakeDirectory(*Directory, true);
  const bool bSaved = FFileHelper::SaveStringToFile(Json, *(Directory / TEXT("external-checkout.json")));
  UE_LOG(LogTemp, Display, TEXT("NuxieLab external protocol probe: %s (report saved: %s). This is not store purchase evidence."), *Json, bSaved ? TEXT("yes") : TEXT("no"));
}
bool ProbeExternalShutdown(UNuxieSubsystem* Client, UNuxiePurchaseRequest* Purchase, UNuxieRestoreRequest* Restore) {
  const FString Kind = Purchase ? TEXT("purchase") : TEXT("restore");
  if (ExternalProbeOutcome(TEXT("externalShutdownKind")) != Kind) return false;
  auto Report = MakeShared<FJsonObject>();
  Report->SetStringField(TEXT("kind"), Kind);
  Report->SetBoolField(TEXT("pendingBeforeShutdown"), Purchase ? Purchase->IsPending() : Restore->IsPending());
  const double Started = FPlatformTime::Seconds();
  // The game may shut down while native UI owns input. Dismissing that UI first
  // would allow its in-flight checkout to finish and would not test this contract.
  Client->Shutdown(FNuxieCompletion::CreateLambda([
      Report, Started, WeakClient = TWeakObjectPtr<UNuxieSubsystem>(Client),
      WeakPurchase = TWeakObjectPtr<UNuxiePurchaseRequest>(Purchase),
      WeakRestore = TWeakObjectPtr<UNuxieRestoreRequest>(Restore)](const FNuxieResult& Result) {
    const bool bRequestRetained = WeakPurchase.IsValid() || WeakRestore.IsValid();
    const bool bPending = WeakPurchase.IsValid() ? WeakPurchase->IsPending() : WeakRestore.IsValid() && WeakRestore->IsPending();
    const bool bLateRejected = WeakPurchase.IsValid()
        ? !WeakPurchase->TryComplete(ENuxiePurchaseOutcome::Cancelled, TEXT("Late shutdown probe"))
        : WeakRestore.IsValid() && !WeakRestore->TryComplete(ENuxieRestoreOutcome::Failed, TEXT("Late shutdown probe"));
    const bool bUnconfigured = WeakClient.IsValid() && WeakClient->GetStatus().Kind == ENuxieStatusKind::Unconfigured;
    Report->SetBoolField(TEXT("shutdownSucceeded"), Result.IsSuccess());
    Report->SetBoolField(TEXT("requestRetained"), bRequestRetained);
    Report->SetBoolField(TEXT("pendingAfterShutdown"), bPending);
    Report->SetBoolField(TEXT("lateCompletionRejected"), bLateRejected);
    Report->SetBoolField(TEXT("statusUnconfigured"), bUnconfigured);
    Report->SetNumberField(TEXT("elapsedSeconds"), FPlatformTime::Seconds() - Started);
    Report->SetBoolField(TEXT("passed"), Report->GetBoolField(TEXT("pendingBeforeShutdown")) &&
        Result.IsSuccess() && bRequestRetained && !bPending && bLateRejected && bUnconfigured);
    Report->SetStringField(TEXT("timestamp"), FDateTime::UtcNow().ToIso8601());
    FString Json; FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Json));
    IFileManager::Get().MakeDirectory(*LabDirectory(), true);
    const bool bSaved = FFileHelper::SaveStringToFile(Json, *(LabDirectory() / TEXT("external-shutdown.json")));
    UE_LOG(LogTemp, Display, TEXT("NuxieLab external shutdown probe: %s (report saved: %s)."), *Json, bSaved ? TEXT("yes") : TEXT("no"));
  }));
  return true;
}
void ProbeExternalPurchase(UNuxiePurchaseRequest* Request) {
  const FString Name = ExternalProbeOutcome(TEXT("externalPurchaseOutcome"));
  if (Name.IsEmpty()) return;
  ENuxiePurchaseOutcome Outcome;
  if (Name == TEXT("purchased")) Outcome = ENuxiePurchaseOutcome::Purchased;
  else if (Name == TEXT("cancelled")) Outcome = ENuxiePurchaseOutcome::Cancelled;
  else if (Name == TEXT("pending")) Outcome = ENuxiePurchaseOutcome::Pending;
  else if (Name == TEXT("failed")) Outcome = ENuxiePurchaseOutcome::Failed;
  else { UE_LOG(LogTemp, Error, TEXT("NuxieLab: invalid externalPurchaseOutcome; request retained.")); return; }
  auto Report = MakeShared<FJsonObject>();
  Report->SetStringField(TEXT("kind"), TEXT("purchase"));
  Report->SetStringField(TEXT("outcome"), Name);
  const auto& Product = Request->Product;
  Report->SetStringField(TEXT("platform"), Product.Platform);
  Report->SetStringField(TEXT("productId"), Product.ProductId);
  Report->SetStringField(TEXT("storeProductId"), Product.StoreProductId);
  Report->SetStringField(TEXT("placementId"), Product.PlacementId);
  Report->SetStringField(TEXT("displayPrice"), Product.DisplayPrice);
  Report->SetBoolField(TEXT("hasBasePlanId"), Product.bHasBasePlanId);
  Report->SetStringField(TEXT("basePlanId"), Product.BasePlanId);
  Report->SetBoolField(TEXT("hasOfferId"), Product.bHasOfferId);
  Report->SetStringField(TEXT("offerId"), Product.OfferId);
  Report->SetBoolField(TEXT("invalidOutcomeRejected"), !Request->TryComplete(static_cast<ENuxiePurchaseOutcome>(255), TEXT("Invalid protocol probe")));
  Report->SetBoolField(TEXT("pendingAfterInvalid"), Request->IsPending());
  Report->SetBoolField(TEXT("completionAccepted"), Request->TryComplete(Outcome, TEXT("Simulated development controller outcome")));
  Report->SetBoolField(TEXT("duplicateRejected"), !Request->TryComplete(Outcome, TEXT("Duplicate protocol probe")));
  Report->SetBoolField(TEXT("pendingAfterCompletion"), Request->IsPending());
  SaveExternalProbe(Report);
}
void ProbeExternalRestore(UNuxieRestoreRequest* Request) {
  const FString Name = ExternalProbeOutcome(TEXT("externalRestoreOutcome"));
  if (Name.IsEmpty()) return;
  ENuxieRestoreOutcome Outcome;
  if (Name == TEXT("restored")) Outcome = ENuxieRestoreOutcome::Restored;
  else if (Name == TEXT("noPurchases")) Outcome = ENuxieRestoreOutcome::NoPurchases;
  else if (Name == TEXT("failed")) Outcome = ENuxieRestoreOutcome::Failed;
  else { UE_LOG(LogTemp, Error, TEXT("NuxieLab: invalid externalRestoreOutcome; request retained.")); return; }
  auto Report = MakeShared<FJsonObject>();
  Report->SetStringField(TEXT("kind"), TEXT("restore"));
  Report->SetStringField(TEXT("outcome"), Name);
  Report->SetBoolField(TEXT("invalidOutcomeRejected"), !Request->TryComplete(static_cast<ENuxieRestoreOutcome>(255), TEXT("Invalid protocol probe")));
  Report->SetBoolField(TEXT("pendingAfterInvalid"), Request->IsPending());
  Report->SetBoolField(TEXT("completionAccepted"), Request->TryComplete(Outcome, TEXT("Simulated development controller outcome")));
  Report->SetBoolField(TEXT("duplicateRejected"), !Request->TryComplete(Outcome, TEXT("Duplicate protocol probe")));
  Report->SetBoolField(TEXT("pendingAfterCompletion"), Request->IsPending());
  SaveExternalProbe(Report);
}
#endif
// Native translation of Nuxie's dark canvas, smoked surfaces and foreground tokens.
const FLinearColor Canvas(0.018f, 0.017f, 0.025f, 1);
const FLinearColor Surface(0.09f, 0.09f, 0.11f, 1);
const FLinearColor Hover(0.14f, 0.14f, 0.17f, 1);
const FLinearColor Primary(0.36f, 0.20f, 0.78f, 1);
const FLinearColor Foreground(0.94f, 0.94f, 0.97f, 1);
const TCHAR* SlotName = TEXT("NuxieLabPendingOperation");
USaveGame* LoadLabSave() {
#if PLATFORM_ANDROID
  TArray<uint8> Bytes;
  if (!FFileHelper::LoadFileToArray(Bytes, *(LabDirectory() / TEXT("pending-operation.sav")))) return nullptr;
  return UGameplayStatics::LoadGameFromMemory(Bytes);
#else
  return UGameplayStatics::LoadGameFromSlot(SlotName, 0);
#endif
}
bool SaveLabSave(USaveGame* Save) {
#if PLATFORM_ANDROID
  TArray<uint8> Bytes;
  if (!UGameplayStatics::SaveGameToMemory(Save, Bytes)) return false;
  const FString Directory = LabDirectory();
  if (!IFileManager::Get().MakeDirectory(*Directory, true)) return false;
  const FString Path = Directory / TEXT("pending-operation.sav");
  const FString Temporary = Path + TEXT(".tmp");
  if (!FFileHelper::SaveArrayToFile(Bytes, *Temporary)) return false;
  // Android's platform move uses rename; do not delete the last good save first.
  return FPlatformFileManager::Get().GetPlatformFile().MoveFile(*Path, *Temporary);
#else
  return UGameplayStatics::SaveGameToSlot(Save, SlotName, 0);
#endif
}
}
void UNuxieLabPresentation::Initialize(FSubsystemCollectionBase& Collection) {
  Super::Initialize(Collection); Collection.InitializeDependency<UNuxieSubsystem>();
  Client = GetGameInstance()->GetSubsystem<UNuxieSubsystem>();
  Client->OnIdentityChanged.AddDynamic(this, &UNuxieLabPresentation::Identity);
  Client->OnStatusChanged.AddDynamic(this, &UNuxieLabPresentation::Status);
  MapLoaded = FCoreUObjectDelegates::PostLoadMapWithWorld.AddUObject(this, &UNuxieLabPresentation::ApplyPause);
}
void UNuxieLabPresentation::RestorePause() {
  if (bOwnsPause && PausedWorld.IsValid()) UGameplayStatics::SetGamePaused(PausedWorld.Get(), false);
  bOwnsPause = false; PausedWorld.Reset();
}
void UNuxieLabPresentation::ApplyPause(UWorld* World) {
  if (!World || World->GetGameInstance() != GetGameInstance() || !bPresenting || PausedWorld.Get() == World) return;
  RestorePause(); PausedWorld = World;
  // Preserve a pause that belonged to the game before the native screen appeared.
  if (!UGameplayStatics::IsGamePaused(World)) bOwnsPause = UGameplayStatics::SetGamePaused(World, true);
}
void UNuxieLabPresentation::SetPresenting(bool bInPresenting) {
  bPresenting = bInPresenting;
  if (bPresenting) ApplyPause(GetWorld());
  else RestorePause();
}
void UNuxieLabPresentation::Identity(const FNuxieIdentity&) { bPresenting = false; RestorePause(); }
void UNuxieLabPresentation::Status(const FNuxieStatus& Value) {
  if (Value.Kind == ENuxieStatusKind::ShuttingDown || Value.Kind == ENuxieStatusKind::Unconfigured) { bPresenting = false; RestorePause(); }
}
void UNuxieLabPresentation::Deinitialize() {
  Client->OnStatusChanged.RemoveAll(this); Client->OnIdentityChanged.RemoveAll(this);
  FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(MapLoaded);
  bPresenting = false; RestorePause(); Super::Deinitialize();
}
void UNuxieLabBilling::BeginPurchase_Implementation(UNuxiePurchaseRequest* Request) {
  if (Purchase && Purchase->IsPending()) { Request->TryComplete(ENuxiePurchaseOutcome::Failed, TEXT("The Lab already has a checkout.")); return; }
  Purchase = Request;
#if UE_BUILD_DEVELOPMENT
  if (ProbeExternalShutdown(GetGameInstance()->GetSubsystem<UNuxieSubsystem>(), Request, nullptr)) return;
  ProbeExternalPurchase(Request);
#endif
  UE_LOG(LogTemp, Display, TEXT("NuxieLab external checkout retained. Use Cancel external checkout, or wait for the native deadline. Inspect Purchase.Product for the selected store offer."));
}
void UNuxieLabBilling::BeginRestore_Implementation(UNuxieRestoreRequest* Request) {
  if (Restore && Restore->IsPending()) { Request->TryComplete(ENuxieRestoreOutcome::Failed, TEXT("The Lab already has a restore.")); return; }
  Restore = Request;
#if UE_BUILD_DEVELOPMENT
  if (ProbeExternalShutdown(GetGameInstance()->GetSubsystem<UNuxieSubsystem>(), nullptr, Request)) return;
  ProbeExternalRestore(Request);
#endif
  UE_LOG(LogTemp, Display, TEXT("NuxieLab external restore retained. Use Fail external restore, or wait for the native deadline."));
}
bool UNuxieLabBilling::CancelPurchase() { return Purchase && Purchase->TryComplete(ENuxiePurchaseOutcome::Cancelled, TEXT("Cancelled in the Lab's external billing harness.")); }
bool UNuxieLabBilling::FailRestore() { return Restore && Restore->TryComplete(ENuxieRestoreOutcome::Failed, TEXT("No external store provider is connected to this Lab harness.")); }
void UNuxieLabBilling::Deinitialize() { CancelPurchase(); FailRestore(); Purchase = nullptr; Restore = nullptr; Super::Deinitialize(); }
ANuxieLabGameMode::ANuxieLabGameMode() { PlayerControllerClass = ANuxieLabController::StaticClass(); DefaultPawnClass = nullptr; }
void ANuxieLabController::BeginPlay() {
  Super::BeginPlay(); bShowMouseCursor = true;
  auto* Widget = CreateWidget<UNuxieLabWidget>(this); Widget->AddToViewport(); SetInputMode(FInputModeUIOnly());
}
void UNuxieLabWidget::Button(const FString& Label, TFunction<void()> Action) {
  auto* Control = WidgetTree->ConstructWidget<UNuxieLabButton>(); Control->Action = [this, Action = MoveTemp(Action)]() { if (bOperationPending) { Log(TEXT("Wait for the pending operation to settle.")); return; } Action(); };
  Control->OnClicked.AddDynamic(Control, &UNuxieLabButton::Run);
  FButtonStyle Style = Control->GetStyle();
  Style.SetNormal(FSlateRoundedBoxBrush(Label.StartsWith(TEXT("Configure")) ? Primary : Surface, 14.0f));
  Style.SetHovered(FSlateRoundedBoxBrush(Hover, 14.0f)); Style.SetPressed(FSlateRoundedBoxBrush(Hover, 14.0f));
  Style.SetNormalPadding(FMargin(18, 14)); Style.SetPressedPadding(FMargin(18, 14)); Control->SetStyle(Style);
  auto* Text = WidgetTree->ConstructWidget<UTextBlock>(); Text->SetText(FText::FromString(Label)); Text->SetColorAndOpacity(Foreground);
  Control->AddChild(Text); auto* Slot = Panel->AddChildToVerticalBox(Control); Slot->SetPadding(FMargin(0, 6));
}
UEditableTextBox* UNuxieLabWidget::Input(const FString& Hint, const FString& Value) {
  auto* Control = WidgetTree->ConstructWidget<UEditableTextBox>(); Control->SetHintText(FText::FromString(Hint)); Control->SetText(FText::FromString(Value));
  FEditableTextBoxStyle Style = Control->GetWidgetStyle();
  Style.SetBackgroundImageNormal(FSlateRoundedBoxBrush(Surface, 14.0f)); Style.SetBackgroundImageHovered(FSlateRoundedBoxBrush(Hover, 14.0f)); Style.SetBackgroundImageFocused(FSlateRoundedBoxBrush(Hover, 14.0f)); Style.SetPadding(FMargin(16, 12)); Style.SetForegroundColor(Foreground); Control->SetWidgetStyle(Style);
  Panel->AddChildToVerticalBox(Control)->SetPadding(FMargin(0, 6)); return Control;
}
void UNuxieLabWidget::Log(const FString& Text) {
  UE_LOG(LogTemp, Display, TEXT("NuxieLab: %s"), *Text);
  Output->SetText(FText::FromString(Text + TEXT("\n\n") + Output->GetText().ToString().Left(6000)));
#if UE_BUILD_DEVELOPMENT
  auto Observation = MakeShared<FJsonObject>();
  Observation->SetStringField(TEXT("message"), Text);
  Observation->SetStringField(TEXT("timestamp"), FDateTime::UtcNow().ToIso8601());
  Observation->SetStringField(TEXT("map"), GetWorld()->GetMapName());
  Observation->SetBoolField(TEXT("paused"), UGameplayStatics::IsGamePaused(this));
  Observation->SetBoolField(TEXT("presenting"), GetGameInstance()->GetSubsystem<UNuxieLabPresentation>()->IsPresenting());
  FString Line; FJsonSerializer::Serialize(Observation, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Line));
  const FString Directory = LabDirectory();
  IFileManager::Get().MakeDirectory(*Directory, true);
  FFileHelper::SaveStringToFile(Line + TEXT("\n"), *(Directory / TEXT("observations.jsonl")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
#endif
}
FNuxieCompletion UNuxieLabWidget::Completion(const FString& Label) {
  return FNuxieCompletion::CreateWeakLambda(this, [this, Label](const FNuxieResult& Result) { Log(Result.IsSuccess() ? Label + TEXT(": success") : Label + TEXT(": ") + Result.GetError().Message); });
}
TSharedRef<SWidget> UNuxieLabWidget::RebuildWidget() {
  Client = GetGameInstance() ? GetGameInstance()->GetSubsystem<UNuxieSubsystem>() : nullptr;
  auto* Border = WidgetTree->ConstructWidget<UBorder>(); Border->SetBrushColor(Canvas); Border->SetPadding(FMargin(24, 48)); auto* Safe = WidgetTree->ConstructWidget<USafeZone>(); Safe->AddChild(Border); WidgetTree->RootWidget = Safe;
  auto* Scroll = WidgetTree->ConstructWidget<UScrollBox>(); Border->SetContent(Scroll);
  Panel = WidgetTree->ConstructWidget<UVerticalBox>(); Scroll->AddChild(Panel);
  auto* Title = WidgetTree->ConstructWidget<UTextBlock>(); Title->SetText(FText::FromString(TEXT("Nuxie SDK Lab"))); Title->SetFont(FSlateFontInfo(Title->GetFont().FontObject, 28)); Panel->AddChildToVerticalBox(Title);
  const auto Options = UNuxieSettings::GetProjectOptions();
#if PLATFORM_IOS
  PublicKey = Input(TEXT("iOS public key"), Options.IOSPublicKey);
#else
  PublicKey = Input(TEXT("Android public key"), Options.AndroidPublicKey);
#endif
  Customer = Input(TEXT("Development customer ID"), TEXT("unreal-lab"));
  Feature = Input(TEXT("Metered feature ID"), TEXT("energy")); Event = Input(TEXT("Published trigger event"), TEXT("shop_opened"));
  Output = WidgetTree->ConstructWidget<UTextBlock>(); Output->SetAutoWrapText(true); Output->SetColorAndOpacity(Foreground);
  Save = Cast<UNuxieLabSave>(LoadLabSave());
  if (!Save) Save = NewObject<UNuxieLabSave>();
  Button(TEXT("Configure development client"), [this]() { auto Config = UNuxieSettings::GetProjectOptions(); Config.Environment = ENuxieEnvironment::Development; Config.LogLevel = ENuxieLogLevel::Debug; Config.IOSPublicKey = Config.AndroidPublicKey = PublicKey->GetText().ToString(); Client->Configure(Config, Completion(TEXT("Configure"))); });
  Button(TEXT("Configure external billing harness"), [this]() {
    auto Config = UNuxieSettings::GetProjectOptions(); Config.Environment = ENuxieEnvironment::Development;
    Config.IOSPublicKey = Config.AndroidPublicKey = PublicKey->GetText().ToString();
    Config.BillingMode = ENuxieBillingMode::External;
    Config.ExternalController = GetGameInstance()->GetSubsystem<UNuxieLabBilling>();
    Client->Configure(Config, Completion(TEXT("External harness (shutdown first to change billing mode)")));
  });
  Button(TEXT("Inspect external checkout"), [this]() {
    auto* Billing = GetGameInstance()->GetSubsystem<UNuxieLabBilling>();
    Log(FString::Printf(TEXT("Purchase pending: %s · restore pending: %s. This harness cannot grant store access."), Billing->Purchase && Billing->Purchase->IsPending() ? TEXT("yes") : TEXT("no"), Billing->Restore && Billing->Restore->IsPending() ? TEXT("yes") : TEXT("no")));
  });
  Button(TEXT("Cancel external checkout"), [this]() { Log(GetGameInstance()->GetSubsystem<UNuxieLabBilling>()->CancelPurchase() ? TEXT("Cancellation submitted once.") : TEXT("No active purchase, expired request, or duplicate completion.")); });
  Button(TEXT("Fail external restore"), [this]() { Log(GetGameInstance()->GetSubsystem<UNuxieLabBilling>()->FailRestore() ? TEXT("Restore failure submitted once.") : TEXT("No active restore, expired request, or duplicate completion.")); });
  Button(TEXT("Identify customer"), [this]() { Client->Identify(Customer->GetText().ToString(), FNuxieIdentityOptions(), Completion(TEXT("Identify"))); });
  Button(TEXT("Query feature remotely"), [this]() { FNuxieFeatureQuery Query; Query.bRefresh = true; Client->CheckFeature(Feature->GetText().ToString(), Query, FNuxieFeatureCompletion::CreateWeakLambda(this, [this](const TNuxieResult<FNuxieFeatureAccess>& Result) { if (!Result.IsSuccess()) { Log(Result.GetError().Message); return; } const auto& Access = Result.GetValue(); Log(FString::Printf(TEXT("Allowed: %s · unlimited: %s · balance: %s"), Access.bAllowed ? TEXT("yes") : TEXT("no"), Access.bUnlimited ? TEXT("yes") : TEXT("no"), Access.bHasBalance ? *FString::Printf(TEXT("%lld"), Access.Balance) : TEXT("absent"))); })); });
  Button(TEXT("Refresh all features"), [this]() { Client->RefreshFeatures(FNuxieRefreshFeaturesCompletion::CreateWeakLambda(this, [this](const TNuxieResult<FNuxieFeatureCollection>& Result) { if (!Result.IsSuccess()) { Log(Result.GetError().Message); return; } Log(FString::Printf(TEXT("Refreshed %d features."), Result.GetValue().All.Num())); })); });
  Button(TEXT("Spend one / retry saved operation"), [this]() { Spend(); });
  Button(TEXT("Start a new operation"), [this]() { if (!Save->Command.Operation.IsEmpty() && !Save->Resolved.Contains(Save->Command.Operation)) { Log(TEXT("Resolve the saved operation before starting another.")); return; } Save->Command.Operation.Reset(); if (!SaveLabSave(Save)) Log(TEXT("Could not save.")); else Log(TEXT("Next spend will save a new operation.")); });
  Button(TEXT("Validate debit and replay"), [this]() { Validate(); });
  Button(TEXT("Trigger published Experience"), [this]() { Client->Trigger(Event->GetText().ToString(), FNuxieProperties(), Completion(TEXT("Trigger accepted"))); });
  Button(TEXT("Dismiss Experience"), [this]() { Client->Dismiss(Completion(TEXT("Dismiss"))); });
  Button(TEXT("Reset to a new anonymous customer"), [this]() { Client->Reset(Completion(TEXT("Reset"))); });
  Button(TEXT("Travel to other map"), [this]() { UGameplayStatics::OpenLevel(this, FName(GetWorld()->GetMapName().Contains(TEXT("Second")) ? TEXT("Lab") : TEXT("LabSecond"))); });
  Button(TEXT("Shutdown"), [this]() { Client->Shutdown(Completion(TEXT("Shutdown"))); });
  Panel->AddChildToVerticalBox(Output)->SetPadding(FMargin(0, 18));
  if (!Client) return Super::RebuildWidget();
  Client->OnFeaturesChanged.RemoveAll(this); Client->OnAppAction.RemoveAll(this);
  Client->OnFeaturesChanged.AddDynamic(this, &UNuxieLabWidget::FeaturesChanged);
  Client->OnAppAction.AddDynamic(this, &UNuxieLabWidget::AppAction);
  FeaturesChanged(Client->GetFeatureSnapshot());
  return Super::RebuildWidget();
}
void UNuxieLabWidget::NativeDestruct() { if (Client) { Client->OnFeaturesChanged.RemoveAll(this); Client->OnAppAction.RemoveAll(this); } Super::NativeDestruct(); }
void UNuxieLabWidget::FeaturesChanged(const FNuxieFeatureSnapshot& Snapshot) { Log(FString::Printf(TEXT("%s · customer %s · generation %s · revision %s"), *StaticEnum<ENuxieFeatureStateKind>()->GetNameStringByValue(static_cast<int64>(Snapshot.Kind)), *Snapshot.CustomerId, *Snapshot.IdentityGeneration, *Snapshot.Revision)); }
void UNuxieLabWidget::AppAction(const FNuxieAppAction& Value) {
  Log(TEXT("App action: ") + Value.Name + TEXT(" · ") + FString::Printf(TEXT("%d typed payload values"), Value.Payload.Num()));
#if !UE_BUILD_SHIPPING
  // Opt-in device qualification: a local rejection must settle while the
  // native screen remains open, without relying on another native message.
  FString Json; TSharedPtr<FJsonObject> Settings; bool bValidateOverlayDispatch = false;
  if (FFileHelper::LoadFileToString(Json, *(LabDirectory() / TEXT("auto.json"))) &&
      FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Settings) && Settings) {
    Settings->TryGetBoolField(TEXT("validateOverlayDispatch"), bValidateOverlayDispatch);
  }
  if (bValidateOverlayDispatch) {
    Client->CheckFeature(TEXT(""), FNuxieFeatureQuery(), FNuxieFeatureCompletion::CreateWeakLambda(this, [this](const TNuxieResult<FNuxieFeatureAccess>& Result) {
      const bool Passed = !Result.IsSuccess() && Result.GetError().Code == ENuxieErrorCode::InvalidArgument;
      Log(Passed ? TEXT("Overlay local rejection passed.") : TEXT("Overlay local rejection FAILED."));
    }));
  }
  bool bTravel = false;
  if (Settings && Settings->TryGetBoolField(TEXT("travelOnAppAction"), bTravel) && bTravel && Value.Name == TEXT("unreal_qa_action")) {
    GetGameInstance()->GetSubsystem<UNuxieLabPresentation>()->SetPresenting(true);
    Settings->SetBoolField(TEXT("travelOnAppAction"), false);
    Settings->SetBoolField(TEXT("resumePresentationTravel"), true);
    FJsonSerializer::Serialize(Settings.ToSharedRef(), TJsonWriterFactory<>::Create(&Json));
    if (!FFileHelper::SaveStringToFile(Json, *(LabDirectory() / TEXT("auto.json")))) { Log(TEXT("Cannot persist presentation travel continuation.")); return; }
    Log(TEXT("Travel requested while Experience is open."));
    UGameplayStatics::OpenLevel(this, FName(TEXT("LabSecond")));
  }
#endif
}
void UNuxieLabWidget::Spend() {
  if (Save->Command.Operation.IsEmpty()) {
    Save->Customer = Client->GetFeatureSnapshot().CustomerId;
    if (Save->Customer.IsEmpty()) { Log(TEXT("Wait for customer identity before saving an action.")); return; }
    Save->Feature = Feature->GetText().ToString(); Save->Command.Amount = 1; Save->Command.Operation = FGuid::NewGuid().ToString();
    if (!SaveLabSave(Save)) { Save->Command.Operation.Reset(); Log(TEXT("Save failed; no spend was sent.")); return; }
  }
  if (Save->Customer != Client->GetFeatureSnapshot().CustomerId) { Log(TEXT("The saved operation belongs to another customer. Reidentify that customer before retrying.")); return; }
  bOperationPending = true;
  Client->SpendFeature(Save->Feature, Save->Command, FNuxieSpendCompletion::CreateWeakLambda(this, [this](const TNuxieResult<FNuxieSpendResult>& Result) {
    bOperationPending = false;
    if (!Result.IsSuccess()) { Log(TEXT("Pending operation retained: ") + Result.GetError().Message); return; }
    const auto& Spend = Result.GetValue();
    if (Spend.Operation != Save->Command.Operation) { Log(TEXT("Spend operation mismatch.")); return; }
    if (Spend.bSpent && !Save->Applied.Contains(Spend.Operation)) {
      Save->Applied.Add(Spend.Operation);
      Save->Resolved.AddUnique(Spend.Operation);
      if (!SaveLabSave(Save)) { Save->Applied.Remove(Spend.Operation); Save->Resolved.Remove(Spend.Operation); Log(TEXT("Could not persist gameplay application; retry the same operation.")); return; }
      // The saved Applied set is this Lab's gameplay effect: one earned action per accepted operation.
    }
    if (!Spend.bSpent) { Save->Resolved.AddUnique(Spend.Operation); if (!SaveLabSave(Save)) { Save->Resolved.Remove(Spend.Operation); Log(TEXT("Could not persist the denied outcome; retry the saved operation.")); return; } }
    Log(FString::Printf(TEXT("%s · balance %lld · applied actions %d · operation %s"), Spend.bSpent ? TEXT("spent") : (Spend.bHasReason ? *Spend.Reason : TEXT("denied")), Spend.Balance, Save->Applied.Num(), *Spend.Operation));
  }));
}
void UNuxieLabWidget::ValidationFinished(bool bPassed, const FString& Message) {
  bOperationPending = false;
  auto Report = MakeShared<FJsonObject>();
  Report->SetBoolField(TEXT("passed"), bPassed);
  Report->SetStringField(TEXT("message"), Message);
  Report->SetStringField(TEXT("timestamp"), FDateTime::UtcNow().ToIso8601());
  Report->SetStringField(TEXT("customerId"), Save->Customer);
  Report->SetStringField(TEXT("featureId"), Save->Feature);
  Report->SetStringField(TEXT("operation"), Save->Command.Operation);
  FString Json;
  FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Json));
  const FString Directory = LabDirectory();
  IFileManager::Get().MakeDirectory(*Directory, true);
  const bool bSaved = FFileHelper::SaveStringToFile(Json, *(Directory / TEXT("validation.json")));
  Log((bPassed ? TEXT("PASS: ") : TEXT("FAIL: ")) + Message + (bSaved ? (FString(TEXT(" Report: ")) + (Directory / TEXT("validation.json"))) : TEXT(" Could not save the validation report.")));
}
void UNuxieLabWidget::Validate() {
  if (!Save->Command.Operation.IsEmpty() && !Save->Resolved.Contains(Save->Command.Operation)) { Log(TEXT("Resolve the saved operation before validation.")); return; }
  const FString CustomerId = Client->GetFeatureSnapshot().CustomerId;
  if (CustomerId.IsEmpty()) { Log(TEXT("Configure and identify before validation.")); return; }
  const FString FeatureId = Feature->GetText().ToString();
  FNuxieFeatureQuery Query; Query.bRefresh = true;
  bOperationPending = true;
  Client->CheckFeature(FeatureId, Query, FNuxieFeatureCompletion::CreateWeakLambda(this, [this, CustomerId, FeatureId, Query](const TNuxieResult<FNuxieFeatureAccess>& Before) {
    if (!Before.IsSuccess()) { ValidationFinished(false, TEXT("Initial feature query: ") + Before.GetError().Message); return; }
    const auto Initial = Before.GetValue();
    if (!Initial.bHasBalance || Initial.bUnlimited || Initial.Balance < 1) { ValidationFinished(false, TEXT("The spending feature needs a finite balance of at least one.")); return; }
    if (Client->GetFeatureSnapshot().CustomerId != CustomerId) { ValidationFinished(false, TEXT("Identity changed before the debit.")); return; }
    Save->Customer = CustomerId; Save->Feature = FeatureId; Save->Command = FNuxieSpendCommand(); Save->Command.Operation = FGuid::NewGuid().ToString();
    if (!SaveLabSave(Save)) { Save->Command.Operation.Reset(); ValidationFinished(false, TEXT("Cannot save the pending operation; no debit was sent.")); return; }
    const auto Command = Save->Command;
    Client->SpendFeature(FeatureId, Command, FNuxieSpendCompletion::CreateWeakLambda(this, [this, FeatureId, Query, Initial, Command](const TNuxieResult<FNuxieSpendResult>& First) {
      if (!First.IsSuccess()) { ValidationFinished(false, TEXT("Debit unresolved; retry the saved ID: ") + First.GetError().Message); return; }
      const auto Spend = First.GetValue();
      if (Spend.Operation != Command.Operation) { ValidationFinished(false, TEXT("Spend operation differs.")); return; }
      if (!Spend.bSpent) {
        Save->Resolved.AddUnique(Command.Operation); if (!SaveLabSave(Save)) Save->Resolved.Remove(Command.Operation);
        ValidationFinished(false, TEXT("Expected a newly accepted debit; received ") + (Spend.bHasReason ? Spend.Reason : TEXT("denied"))); return;
      }
      Save->Applied.AddUnique(Command.Operation); Save->Resolved.AddUnique(Command.Operation);
      if (!SaveLabSave(Save)) { Save->Applied.Remove(Command.Operation); Save->Resolved.Remove(Command.Operation); ValidationFinished(false, TEXT("Could not save gameplay application; retry the saved ID.")); return; }
      Client->SpendFeature(FeatureId, Command, FNuxieSpendCompletion::CreateWeakLambda(this, [this, FeatureId, Query, Initial, Command, Spend](const TNuxieResult<FNuxieSpendResult>& Replay) {
        if (!Replay.IsSuccess()) { ValidationFinished(false, TEXT("Replay unresolved: ") + Replay.GetError().Message); return; }
        const auto Second = Replay.GetValue();
        if (!Second.bSpent || Second.Operation != Spend.Operation || Second.Balance != Spend.Balance) { ValidationFinished(false, TEXT("Replay changed the authoritative spend result.")); return; }
        Client->CheckFeature(FeatureId, Query, FNuxieFeatureCompletion::CreateWeakLambda(this, [this, Initial, Command](const TNuxieResult<FNuxieFeatureAccess>& After) {
          if (!After.IsSuccess()) { ValidationFinished(false, TEXT("Final balance unavailable: ") + After.GetError().Message); return; }
          const auto Access = After.GetValue();
          const bool bOk = Access.bHasBalance && !Access.bUnlimited && Access.Balance == Initial.Balance - 1 && Save->Applied.FilterByPredicate([Command](const FString& Id) { return Id == Command.Operation; }).Num() == 1;
          ValidationFinished(bOk, bOk ? TEXT("One debit, one saved action, and exact replay.") : TEXT("Balance delta or saved action count differs."));
        }));
      }));
    }));
  }));
}

void UNuxieLabWidget::LifecycleFinished(bool bPassed, const FString& Message) {
  bOperationPending = false;
  auto Report = MakeShared<FJsonObject>();
  Report->SetBoolField(TEXT("passed"), bPassed); Report->SetStringField(TEXT("message"), Message);
  Report->SetStringField(TEXT("timestamp"), FDateTime::UtcNow().ToIso8601());
  Report->SetStringField(TEXT("map"), GetWorld()->GetMapName());
  FString Json; FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Json));
  IFileManager::Get().MakeDirectory(*LabDirectory(), true);
  FFileHelper::SaveStringToFile(Json, *(LabDirectory() / TEXT("lifecycle.json")));
  Log((bPassed ? TEXT("PASS lifecycle: ") : TEXT("FAIL lifecycle: ")) + Message);
}
void UNuxieLabWidget::RunLifecycle(int32 Step) {
#if UE_BUILD_DEVELOPMENT
  bOperationPending = true;
  Log(FString::Printf(TEXT("Lifecycle step %d"), Step));
  auto Next = FNuxieCompletion::CreateWeakLambda(this, [this, Step](const FNuxieResult& Result) {
    if (!Result.IsSuccess()) { LifecycleFinished(false, Result.GetError().Message); return; }
    RunLifecycle(Step + 1);
  });
  switch (Step) {
    case 0: Client->Dismiss(Next); break;
    case 1: Client->Reset(Next); break;
    case 2: case 4: case 10: case 12:
      Client->GetIdentity(FNuxieIdentityCompletion::CreateWeakLambda(this, [this, Step](const TNuxieResult<FNuxieIdentity>& Result) {
        if (!Result.IsSuccess()) { LifecycleFinished(false, Result.GetError().Message); return; }
        const auto& Identity = Result.GetValue();
        const bool Valid = Step == 2 ? !Identity.bIdentified && !Identity.AnonymousId.IsEmpty() && Identity.CustomerId != Customer->GetText().ToString() : Identity.bIdentified && Identity.CustomerId == Customer->GetText().ToString();
        if (!Valid) { LifecycleFinished(false, TEXT("Identity invariant failed.")); return; }
        if (Step == 12) { LifecycleFinished(true, TEXT("Anonymous reset, reidentify, denied spend/replay, shutdown/reconfigure, and identity across map travel.")); return; }
        RunLifecycle(Step + 1);
      })); break;
    case 3: case 9: Client->Identify(Customer->GetText().ToString(), FNuxieIdentityOptions(), Next); break;
    case 5: {
      FNuxieFeatureQuery Query; Query.bRefresh = true;
      Client->CheckFeature(Feature->GetText().ToString(), Query, FNuxieFeatureCompletion::CreateWeakLambda(this, [this, Query](const TNuxieResult<FNuxieFeatureAccess>& Before) {
        if (!Before.IsSuccess()) {
          const auto& Error = Before.GetError();
          LifecycleFinished(false, FString::Printf(TEXT("Denied-use feature query failed (%s / %s): %s"), *StaticEnum<ENuxieErrorCode>()->GetNameStringByValue(static_cast<int64>(Error.Code)), *Error.NativeCode, *Error.Message));
          return;
        }
        const auto& Access = Before.GetValue();
        if (!Access.bHasBalance || Access.bUnlimited) {
          LifecycleFinished(false, FString::Printf(TEXT("Denied-use check requires a finite balance (hasBalance=%s, unlimited=%s)."), Access.bHasBalance ? TEXT("true") : TEXT("false"), Access.bUnlimited ? TEXT("true") : TEXT("false")));
          return;
        }
        const int64 Balance = Before.GetValue().Balance;
        FNuxieSpendCommand Command; Command.Amount = Balance + 1; Command.Operation = FGuid::NewGuid().ToString();
        Client->SpendFeature(Feature->GetText().ToString(), Command, FNuxieSpendCompletion::CreateWeakLambda(this, [this, Query, Command, Balance](const TNuxieResult<FNuxieSpendResult>& Denied) {
          if (!Denied.IsSuccess() || Denied.GetValue().bSpent) { LifecycleFinished(false, TEXT("Over-balance spend was not denied.")); return; }
          Client->SpendFeature(Feature->GetText().ToString(), Command, FNuxieSpendCompletion::CreateWeakLambda(this, [this, Query, Balance](const TNuxieResult<FNuxieSpendResult>& Replay) {
            if (!Replay.IsSuccess() || Replay.GetValue().bSpent || Replay.GetValue().Balance != Balance) { LifecycleFinished(false, TEXT("Denied spend did not replay cleanly.")); return; }
            Client->CheckFeature(Feature->GetText().ToString(), Query, FNuxieFeatureCompletion::CreateWeakLambda(this, [this, Balance](const TNuxieResult<FNuxieFeatureAccess>& After) {
              if (!After.IsSuccess() || !After.GetValue().bHasBalance || After.GetValue().Balance != Balance) { LifecycleFinished(false, TEXT("Denied spend changed the balance.")); return; }
              RunLifecycle(6);
            }));
          }));
        }));
      })); break;
    }
    case 6: Client->Shutdown(Next); break;
    case 7:
      if (Client->GetStatus().Kind != ENuxieStatusKind::Unconfigured) { LifecycleFinished(false, TEXT("Shutdown did not clear configured status.")); return; }
      RunLifecycle(8); break;
    case 8: {
      FNuxieOptions Options; Options.IOSPublicKey = Options.AndroidPublicKey = PublicKey->GetText().ToString(); Options.Environment = ENuxieEnvironment::Development;
      Client->Configure(Options, Next); break;
    }
    case 11: {
      const FString Path = LabDirectory() / TEXT("auto.json");
      FString Json; TSharedPtr<FJsonObject> Settings;
      if (!FFileHelper::LoadFileToString(Json, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Settings)) { LifecycleFinished(false, TEXT("Cannot save map-travel continuation.")); return; }
      Settings->SetBoolField(TEXT("resumeLifecycle"), true); Settings->SetBoolField(TEXT("lifecycle"), false);
      FJsonSerializer::Serialize(Settings.ToSharedRef(), TJsonWriterFactory<>::Create(&Json));
      if (!FFileHelper::SaveStringToFile(Json, *Path)) { LifecycleFinished(false, TEXT("Cannot persist continuation.")); return; }
      UGameplayStatics::OpenLevel(this, FName(TEXT("LabSecond"))); break;
    }
    default: LifecycleFinished(false, TEXT("Unknown lifecycle step."));
  }
#endif
}

void UNuxieLabWidget::NativeConstruct() {
  Super::NativeConstruct();
#if UE_BUILD_DEVELOPMENT
  // Explicit, local opt-in for device validation; no private SDK hooks or synthetic grants.
  const FString Path = LabDirectory() / TEXT("auto.json");
  Log(TEXT("Development runner settings: ") + Path);
  FString Json; TSharedPtr<FJsonObject> Settings;
  if (!FFileHelper::LoadFileToString(Json, *Path)) { Log(TEXT("No development runner settings loaded; use the Lab controls for manual validation.")); return; }
  if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Settings) || !Settings) { Log(TEXT("Invalid development runner JSON.")); return; }
  FString Key, CustomerId, FeatureId;
  if (!Settings->TryGetStringField(TEXT("publicKey"), Key) || !Settings->TryGetStringField(TEXT("customerId"), CustomerId) || !Settings->TryGetStringField(TEXT("featureId"), FeatureId)) { Log(TEXT("Development runner requires publicKey, customerId, featureId.")); return; }
  PublicKey->SetText(FText::FromString(Key)); Customer->SetText(FText::FromString(CustomerId)); Feature->SetText(FText::FromString(FeatureId));
  bool bResumePresentation = false; Settings->TryGetBoolField(TEXT("resumePresentationTravel"), bResumePresentation);
  if (bResumePresentation) {
    Settings->SetBoolField(TEXT("resumePresentationTravel"), false);
    FJsonSerializer::Serialize(Settings.ToSharedRef(), TJsonWriterFactory<>::Create(&Json));
    if (!FFileHelper::SaveStringToFile(Json, *Path)) { Log(TEXT("Cannot clear presentation travel continuation.")); return; }
    // A public async call observes the destination after PostLoadMap applied pause.
    Client->GetIdentity(FNuxieIdentityCompletion::CreateWeakLambda(this, [this, CustomerId](const TNuxieResult<FNuxieIdentity>& Result) {
      const bool bPassed = Result.IsSuccess() && Result.GetValue().CustomerId == CustomerId &&
        GetWorld()->GetMapName().Contains(TEXT("Second")) && Client->GetStatus().Kind == ENuxieStatusKind::Ready &&
        GetGameInstance()->GetSubsystem<UNuxieLabPresentation>()->IsPresenting() && UGameplayStatics::IsGamePaused(this);
      Log(bPassed ? TEXT("Presentation travel passed.") : TEXT("Presentation travel FAILED."));
    }));
    return;
  }
  bool bResumeLifecycle = false; Settings->TryGetBoolField(TEXT("resumeLifecycle"), bResumeLifecycle);
  if (bResumeLifecycle) {
    Settings->SetBoolField(TEXT("resumeLifecycle"), false); Settings->SetBoolField(TEXT("configureOnly"), true);
    FJsonSerializer::Serialize(Settings.ToSharedRef(), TJsonWriterFactory<>::Create(&Json)); FFileHelper::SaveStringToFile(Json, *Path);
    if (!GetWorld()->GetMapName().Contains(TEXT("Second")) || Client->GetStatus().Kind != ENuxieStatusKind::Ready) { LifecycleFinished(false, TEXT("Configured client did not survive map travel.")); return; }
    RunLifecycle(12); return;
  }
  bool bLifecycle = false; Settings->TryGetBoolField(TEXT("lifecycle"), bLifecycle);
  bool bGameOwnedPause = false; Settings->TryGetBoolField(TEXT("gameOwnedPause"), bGameOwnedPause);
  if (bGameOwnedPause) {
    const bool bPaused = UGameplayStatics::SetGamePaused(this, true);
    Log(bPaused ? TEXT("Game-owned pause established before configuration.") : TEXT("Game-owned pause FAILED."));
    if (!bPaused) return;
  }
  FNuxieOptions Options; Options.IOSPublicKey = Options.AndroidPublicKey = Key; Options.Environment = ENuxieEnvironment::Development; Options.LogLevel = ENuxieLogLevel::Debug;
  bool bExternalBilling = false; Settings->TryGetBoolField(TEXT("externalBilling"), bExternalBilling);
  if (bExternalBilling) {
    Options.BillingMode = ENuxieBillingMode::External;
    Options.ExternalController = GetGameInstance()->GetSubsystem<UNuxieLabBilling>();
  }
  bool bConfigureOnly = false; Settings->TryGetBoolField(TEXT("configureOnly"), bConfigureOnly);
  FString TriggerEvent; if (Settings->TryGetStringField(TEXT("triggerEvent"), TriggerEvent)) Event->SetText(FText::FromString(TriggerEvent));
  bOperationPending = true;
  Log(TEXT("Development runner settings loaded; configuring the native client."));
  Client->Configure(Options, FNuxieCompletion::CreateWeakLambda(this, [this, CustomerId, bConfigureOnly, bLifecycle](const FNuxieResult& Setup) {
    if (!Setup.IsSuccess()) { ValidationFinished(false, TEXT("Configure: ") + Setup.GetError().Message); return; }
    Log(TEXT("Automatic configure succeeded."));
    Client->Identify(CustomerId, FNuxieIdentityOptions(), FNuxieCompletion::CreateWeakLambda(this, [this, bConfigureOnly, bLifecycle](const FNuxieResult& Identified) {
      bOperationPending = false;
      if (!Identified.IsSuccess()) { ValidationFinished(false, TEXT("Identify: ") + Identified.GetError().Message); return; }
      Log(TEXT("Automatic identify succeeded.")); if (bLifecycle) RunLifecycle(0); else if (!bConfigureOnly) Validate();
    }));
  }));
#endif
}
