// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#include "InputXRaySubsystem.h"

#include "Engine/Console.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Features/IModularFeatures.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "Input/Events.h"
#include "InputKeyEventArgs.h"
#include "InputXRayAnalysis.h"
#include "InputXRayKeyProcessor.h"
#include "InputXRayModule.h"
#include "InputXRayPressWork.h"
#include "InputXRaySlateRouting.h"
#include "InputXRayStore.h"
#include "InputXRayUIRouterProbe.h"
#include "InputXRayWidgetUtils.h"
#include "Widgets/SViewport.h"

namespace InputXRay
{
	/** Engine ticks to keep watching after release, so Completed/Canceled events are seen. */
	static constexpr int32 TicksToWatchAfterRelease = 4;

	static FString DescribeModifiers(const FModifierKeysState& Mods)
	{
		TArray<FString> Parts;
		if (Mods.IsControlDown()) { Parts.Add(TEXT("Ctrl")); }
		if (Mods.IsShiftDown()) { Parts.Add(TEXT("Shift")); }
		if (Mods.IsAltDown()) { Parts.Add(TEXT("Alt")); }
		if (Mods.IsCommandDown()) { Parts.Add(TEXT("Cmd")); }
		return FString::Join(Parts, TEXT("+"));
	}

	static FString DescribeFocus(uint32 UserIndex)
	{
		TSharedPtr<FSlateUser> User = FSlateApplication::Get().GetUser(UserIndex);
		if (!User.IsValid())
		{
			return TEXT("no Slate user");
		}
		TSharedPtr<SWidget> Focused = User->GetFocusedWidget();
		return Focused.IsValid() ? DescribeWidget(Focused.Get()) : TEXT("nothing");
	}

	static bool IsGameWorldContext(const FWorldContext& Context)
	{
		return (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game) && Context.GameViewport != nullptr;
	}

	static bool IsCommonUIViewportClient(const UGameViewportClient* ViewportClient)
	{
		// Checked by name so this module does not need Common UI.
		for (const UClass* Class = ViewportClient ? ViewportClient->GetClass() : nullptr; Class; Class = Class->GetSuperClass())
		{
			if (Class->GetFName() == TEXT("CommonGameViewportClient"))
			{
				return true;
			}
		}
		return false;
	}

	/** Reads the player controller's input mode and, through any loaded probe, the UI router's. No state is changed. */
	static void CaptureInputModes(FInputXRayPressWork& Work, const APlayerController& PlayerController)
	{
#if UE_ENABLE_DEBUG_DRAWING
		Work.PlayerInputMode = PlayerController.GetCurrentInputModeDebugString();
#endif

		const ULocalPlayer* LocalPlayer = PlayerController.GetLocalPlayer();
		if (!LocalPlayer)
		{
			return;
		}

		TArray<const UInputAction*> MappedActions;
		for (const FInputXRayMappingFate& Fate : Work.Mappings.Fates)
		{
			if (const UInputAction* Action = Fate.Action.Get())
			{
				MappedActions.AddUnique(Action);
			}
		}

		IModularFeatures& Features = IModularFeatures::Get();
		const FName FeatureName = IInputXRayUIRouterProbe::GetModularFeatureName();
		const int32 NumProbes = Features.GetModularFeatureImplementationCount(FeatureName);
		for (int32 Index = 0; Index < NumProbes; ++Index)
		{
			const IInputXRayUIRouterProbe* Probe = static_cast<const IInputXRayUIRouterProbe*>(Features.GetModularFeatureImplementation(FeatureName, Index));
			FInputXRayUIRouterState State;
			if (Probe && Probe->ProbeRouter(*LocalPlayer, Work.Press->Key, MappedActions, State))
			{
				State.bValid = true;
				Work.UIRouter = MoveTemp(State);
				break;
			}
		}
	}
}

bool UInputXRaySubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// Input X-Ray reports into the editor tab, so it only runs inside the editor process.
	return GIsEditor && !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UInputXRaySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	if (FSlateApplication::IsInitialized())
	{
		Processor = MakeShared<FInputXRayKeyProcessor>(this);

		// First slot of the earliest bucket: Input X-Ray sees every key before any other preprocessor can swallow it.
		FInputPreprocessorRegistrationKey Key;
		Key.Type = EInputPreProcessorType::Overlay;
		Key.Priority = 0;
		FSlateApplication::Get().RegisterInputPreProcessor(Processor, Key);
	}

	FInputXRaySlateRouting::AddUser();
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UInputXRaySubsystem::Tick));
	UE_LOG(LogInputXRay, Log, TEXT("Input X-Ray listening for %s"), *GetNameSafe(GetGameInstance()));
}

void UInputXRaySubsystem::Deinitialize()
{
	FTSTicker::RemoveTicker(TickHandle);
	TickHandle.Reset();

	if (Processor.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(Processor);
	}
	Processor.Reset();

	UnbindViewportClient();
	FInputXRaySlateRouting::RemoveUser();

	for (const TSharedPtr<FInputXRayPressWork>& Work : OpenPresses)
	{
		ClosePress(*Work, /*bCheckBindings*/ false);
	}
	OpenPresses.Reset();

	Super::Deinitialize();
}

FString UInputXRaySubsystem::GetClientLabel() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const FWorldContext* Context = GameInstance ? GameInstance->GetWorldContext() : nullptr;
	const UWorld* World = GameInstance ? GameInstance->GetWorld() : nullptr;
	const int32 Instance = Context ? Context->PIEInstance : INDEX_NONE;

	switch (World ? World->GetNetMode() : NM_Standalone)
	{
	case NM_ListenServer:
		return TEXT("Server");
	case NM_Client:
		return FString::Printf(TEXT("Client %d"), Instance);
	default:
		return Instance > 0 ? FString::Printf(TEXT("Game %d"), Instance + 1) : FString(TEXT("Game"));
	}
}

UGameViewportClient* UInputXRaySubsystem::GetViewportClient() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	return GameInstance ? GameInstance->GetGameViewportClient() : nullptr;
}

TSharedPtr<SViewport> UInputXRaySubsystem::GetViewportWidget() const
{
	const UGameViewportClient* ViewportClient = GetViewportClient();
	return ViewportClient ? ViewportClient->GetGameViewportWidget() : nullptr;
}

void UInputXRaySubsystem::BindViewportClient()
{
	UGameViewportClient* ViewportClient = GetViewportClient();
	if (ViewportClient == BoundViewportClient.Get())
	{
		return;
	}
	UnbindViewportClient();
	if (ViewportClient)
	{
		ViewportInputKeyHandle = ViewportClient->OnInputKey().AddUObject(this, &UInputXRaySubsystem::HandleViewportInputKey);
		BoundViewportClient = ViewportClient;
	}
}

void UInputXRaySubsystem::UnbindViewportClient()
{
	if (UGameViewportClient* ViewportClient = BoundViewportClient.Get())
	{
		ViewportClient->OnInputKey().Remove(ViewportInputKeyHandle);
	}
	BoundViewportClient.Reset();
	ViewportInputKeyHandle.Reset();
}

void UInputXRaySubsystem::HandleViewportInputKey(const FInputKeyEventArgs& EventArgs)
{
	if (EventArgs.Event != IE_Pressed && EventArgs.Event != IE_DoubleClick)
	{
		return;
	}
	// The press being routed now is the newest one of this key. Searching from the oldest let
	// an earlier rapid-fire click take the signal, so the new click looked stopped here.
	for (int32 Index = OpenPresses.Num() - 1; Index >= 0; --Index)
	{
		const TSharedPtr<FInputXRayPressWork>& Work = OpenPresses[Index];
		if (Work->Press->Key == EventArgs.Key && !Work->bViewportClientPassedOn)
		{
			Work->bViewportClientPassedOn = true;
			return;
		}
	}
}

bool UInputXRaySubsystem::NoGameViewportHasFocus(uint32 UserIndex)
{
	TSharedPtr<FSlateUser> User = FSlateApplication::Get().GetUser(UserIndex);
	if (!User.IsValid() || !GEngine)
	{
		return true;
	}
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (InputXRay::IsGameWorldContext(Context))
		{
			TSharedPtr<SViewport> Viewport = Context.GameViewport->GetGameViewportWidget();
			if (Viewport.IsValid() && User->IsWidgetInFocusPath(Viewport))
			{
				return false;
			}
		}
	}
	return true;
}

bool UInputXRaySubsystem::IsLowestClient() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const FWorldContext* MyContext = GameInstance ? GameInstance->GetWorldContext() : nullptr;
	if (!MyContext || !GEngine)
	{
		return false;
	}
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (InputXRay::IsGameWorldContext(Context) && Context.PIEInstance < MyContext->PIEInstance)
		{
			return false;
		}
	}
	return true;
}

void UInputXRaySubsystem::HandleRawKey(const FKeyEvent& Event, bool bDown)
{
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	TSharedPtr<SViewport> Viewport = GetViewportWidget();
	TSharedPtr<FSlateUser> User = FSlateApplication::Get().GetUser(Event.GetUserIndex());
	const bool bClientHasFocus = Viewport.IsValid() && User.IsValid() && User->IsWidgetInFocusPath(Viewport);

	// A release only ever closes a press this client already opened, wherever focus is now.
	// A press counts if it is heading for this client's window. Presses no game window
	// receives are reported once, by the lowest client.
	if (bDown && !bClientHasFocus && !(NoGameViewportHasFocus(Event.GetUserIndex()) && IsLowestClient()))
	{
		return;
	}

	HandleRawButton(Event.GetKey(), Event, bDown, bClientHasFocus, /*bIsMouse*/ false);
}

void UInputXRaySubsystem::HandleRawMouseButton(const FPointerEvent& Event, bool bDown)
{
	if (!FSlateApplication::IsInitialized())
	{
		return;
	}

	TSharedPtr<SViewport> Viewport = GetViewportWidget();
	TSharedPtr<FSlateUser> User = FSlateApplication::Get().GetUser(Event.GetUserIndex());
	const bool bClientHasFocus = Viewport.IsValid() && User.IsValid()
		&& (User->DoesWidgetHaveCursorCapture(Viewport) || User->IsWidgetUnderCursor(Viewport));

	// Mouse clicks on editor panels are everyday editor use, not game input: ignore them.
	if (bDown && !bClientHasFocus)
	{
		return;
	}

	HandleRawButton(Event.GetEffectingButton(), Event, bDown, bClientHasFocus, /*bIsMouse*/ true);
}

void UInputXRaySubsystem::HandleRawButton(const FKey& Key, const FInputEvent& Event, bool bDown, bool bClientHasFocus, bool bIsMouse)
{
	const double Now = FPlatformTime::Seconds();
	const FString ClientLabel = GetClientLabel();
	BindViewportClient();

	FInputXRayRawKeyEvent Raw;
	Raw.Time = Now;
	Raw.Frame = GFrameCounter;
	Raw.Key = Key;
	Raw.bDown = bDown;
	Raw.bRepeat = bDown && Event.IsRepeat();
	Raw.UserIndex = Event.GetUserIndex();
	Raw.Modifiers = InputXRay::DescribeModifiers(Event.GetModifierKeys());
	Raw.ClientLabel = ClientLabel;
	Raw.bClientHasFocus = bClientHasFocus;

	if (!bDown)
	{
		// Release: only interesting if one of our presses is waiting for it.
		for (const TSharedPtr<FInputXRayPressWork>& Work : OpenPresses)
		{
			if (Work->Press->Key == Key && Work->Press->ReleaseTime < 0.0)
			{
				Work->Press->ReleaseTime = Now;
				FInputXRayStore::Get().AddRawEvent(MoveTemp(Raw));
				return;
			}
		}
		return;
	}

	Raw.FocusedWidget = bIsMouse ? FString() : InputXRay::DescribeFocus(Event.GetUserIndex());
	const FString FocusedWidget = Raw.FocusedWidget;
	FInputXRayStore::Get().AddRawEvent(MoveTemp(Raw));

	// Auto-repeat while held belongs to the press already open.
	if (Event.IsRepeat())
	{
		return;
	}

	TSharedPtr<FInputXRayPressWork> Work = MakeShared<FInputXRayPressWork>(
		FInputXRayStore::Get().AddPress(Key, ClientLabel, Event.GetUserIndex(), Now));
	Work->bIsMouse = bIsMouse;
	Work->PressFrame = GFrameCounter;
	Work->InputDevice = Event.GetInputDeviceId();
	Work->bClientHasFocus = bClientHasFocus;
	Work->FocusedWidget = FocusedWidget;
	Work->Modifiers = InputXRay::DescribeModifiers(Event.GetModifierKeys());

	// This runs inside Slate's processing of the event, so the routing listener's current record is this press.
	if (const FInputXRaySlateRouting* Routing = FInputXRaySlateRouting::Get())
	{
		TSharedPtr<FInputXRayRoutingRecord> Record = Routing->GetCurrentRecord();
		if (Record.IsValid() && Record->Key == Key)
		{
			Work->Routing = Record;
		}
	}

	// State of the viewport client before the key reaches it.
	if (UGameViewportClient* ViewportClient = GetViewportClient())
	{
		Work->ViewportClientClass = InputXRay::ShortName(ViewportClient->GetClass()->GetName());
		Work->bViewportClientIsCommonUI = InputXRay::IsCommonUIViewportClient(ViewportClient);
		Work->bViewportIgnoredInput = ViewportClient->IgnoreInput();
	}

	// Enhanced Input's mapping state as it was the moment before the key arrived.
	if (bClientHasFocus)
	{
		if (const APlayerController* PlayerController = FindPlayerController(*Work))
		{
			Work->Mappings = InputXRay::SnapshotMappings(PlayerController, Key);
			Work->ActionSamples.SetNum(Work->Mappings.Fates.Num());
			InputXRay::CaptureInputModes(*Work, *PlayerController);
		}
	}

	Analyze(*Work);
	OpenPresses.Add(Work);
}

APlayerController* UInputXRaySubsystem::FindPlayerController(const FInputXRayPressWork& Work) const
{
	UGameViewportClient* ViewportClient = GetViewportClient();
	const ULocalPlayer* LocalPlayer = (ViewportClient && GEngine) ? GEngine->GetLocalPlayerFromInputDevice(ViewportClient, Work.InputDevice) : nullptr;
	return LocalPlayer ? LocalPlayer->PlayerController.Get() : nullptr;
}

void UInputXRaySubsystem::SampleGameState(FInputXRayPressWork& Work) const
{
	UGameViewportClient* ViewportClient = GetViewportClient();
	if (!ViewportClient || !GEngine)
	{
		return;
	}

	if (const UConsole* Console = ViewportClient->ViewportConsole)
	{
		static const FName NAME_ConsoleTyping(TEXT("Typing"));
		static const FName NAME_ConsoleOpen(TEXT("Open"));
		Work.bConsoleOpen |= Console->ConsoleState == NAME_ConsoleTyping || Console->ConsoleState == NAME_ConsoleOpen;
	}

	const ULocalPlayer* LocalPlayer = GEngine->GetLocalPlayerFromInputDevice(ViewportClient, Work.InputDevice);
	Work.bHasLocalPlayer = LocalPlayer != nullptr;
	const APlayerController* PlayerController = LocalPlayer ? LocalPlayer->PlayerController.Get() : nullptr;
	Work.bHasPlayerController = PlayerController != nullptr;
	if (!PlayerController)
	{
		return;
	}
	Work.PlayerControllerName = InputXRay::ShortName(PlayerController->GetName());
	Work.PawnName = PlayerController->GetPawn() ? InputXRay::ShortName(PlayerController->GetPawn()->GetName()) : FString();
	Work.bInputEnabled = PlayerController->InputEnabled();

	const FKey& Key = Work.Press->Key;
	if (const UPlayerInput* PlayerInput = PlayerController->PlayerInput)
	{
		Work.bPlayerInputSaw |= PlayerInput->WasJustPressed(Key) || PlayerInput->IsPressed(Key);
	}

	// The player controller may not have existed yet when the key went down.
	if (!Work.Mappings.bTaken && Work.bClientHasFocus)
	{
		Work.Mappings = InputXRay::SnapshotMappings(PlayerController, Key);
		Work.ActionSamples.SetNum(Work.Mappings.Fates.Num());
		InputXRay::CaptureInputModes(Work, *PlayerController);
	}

	for (int32 Index = 0; Index < Work.Mappings.Fates.Num(); ++Index)
	{
		FInputXRayMappingFate& Fate = Work.Mappings.Fates[Index];
		if (Fate.bLive)
		{
			InputXRay::SampleAction(PlayerController, Fate, Work.ActionSamples[Index]);
			Fate.bIgnoredUntilRelease |= InputXRay::IsKeyIgnoredUntilRelease(PlayerController, Key, Fate.Action.Get());
		}
	}
}

bool UInputXRaySubsystem::Tick(float DeltaTime)
{
	BindViewportClient();

	for (int32 Index = OpenPresses.Num() - 1; Index >= 0; --Index)
	{
		FInputXRayPressWork& Work = *OpenPresses[Index];
		++Work.TicksSincePress;
		if (Work.Press->ReleaseTime >= 0.0)
		{
			++Work.TicksSinceRelease;
		}

		SampleGameState(Work);

		if (Work.TicksSinceRelease >= InputXRay::TicksToWatchAfterRelease)
		{
			ClosePress(Work);
			OpenPresses.RemoveAt(Index);
		}
		else
		{
			Analyze(Work);
		}
	}

	if (OpenPresses.Num())
	{
		FInputXRayStore::Get().MarkChanged();
	}
	return true;
}

void UInputXRaySubsystem::ClosePress(FInputXRayPressWork& Work, bool bCheckBindings)
{
	Work.Press->bOpen = false;

	// Who listens for the actions that produced events. Done once, at the end, because it walks the input stack.
	APlayerController* PlayerController = bCheckBindings ? FindPlayerController(Work) : nullptr;
	if (PlayerController && PlayerController->GetWorld() && !PlayerController->IsActorBeingDestroyed())
	{
		const int32 NumFates = Work.Mappings.Fates.Num();
		Work.BindingNotes.SetNum(NumFates);
		Work.BindingListens.Init(true, NumFates);
		for (int32 Index = 0; Index < NumFates; ++Index)
		{
			const uint8 Events = Work.ActionSamples.IsValidIndex(Index) ? Work.ActionSamples[Index].EventsSeen : 0;
			if (Work.Mappings.Fates[Index].bLive && Events != 0)
			{
				Work.BindingListens[Index] = InputXRay::DescribeBindings(PlayerController, Work.Mappings.Fates[Index].Action.Get(), Events, Work.BindingNotes[Index]);
			}
		}
		Work.bBindingsChecked = true;
	}

	Analyze(Work);
	FInputXRayStore::Get().MarkChanged();
}

void UInputXRaySubsystem::Analyze(FInputXRayPressWork& Work) const
{
	TSharedPtr<SViewport> Viewport = GetViewportWidget();

	FInputXRayClientContext Client;
	Client.ClientLabel = GetClientLabel();
	Client.ViewportWidget = Viewport.Get();
	InputXRay::AnalyzePress(Work, Client);
}
