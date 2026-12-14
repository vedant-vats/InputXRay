// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "InputXRayEnhancedInput.h"
#include "InputXRayTypes.h"
#include "InputXRayUIRouterProbe.h"

struct FInputXRayRoutingRecord;

/** Evidence collected for one open key press while it travels through the engine. Game thread only. */
struct FInputXRayPressWork
{
	explicit FInputXRayPressWork(const TSharedRef<FInputXRayPress>& InPress)
		: Press(InPress)
	{
	}

	TSharedRef<FInputXRayPress> Press;

	bool bIsMouse = false;
	uint64 PressFrame = 0;
	FInputDeviceId InputDevice;
	/** Engine ticks seen since the press, and since the release. */
	int32 TicksSincePress = 0;
	int32 TicksSinceRelease = 0;

	// Step: keyboard focus / cursor
	bool bClientHasFocus = false;
	FString FocusedWidget;
	FString Modifiers;

	// Step: Slate (preprocessors and widgets), from FSlateDebugging routing events
	TSharedPtr<FInputXRayRoutingRecord> Routing;

	// Step: game viewport client
	FString ViewportClientClass;
	bool bViewportClientIsCommonUI = false;
	bool bViewportIgnoredInput = false;
	/** UGameViewportClient::OnInputKey fired for this press. */
	bool bViewportClientPassedOn = false;

	// Input mode, read the moment before the key reached the viewport client
	/** APlayerController::SetInputMode's last mode ("Game and UI", ...); empty when unknown. */
	FString PlayerInputMode;
	/** UI router state from an IInputXRayUIRouterProbe (Common UI), if one is loaded. */
	FInputXRayUIRouterState UIRouter;

	// Step: player input
	bool bPlayerInputSaw = false;
	bool bConsoleOpen = false;
	bool bHasLocalPlayer = false;
	bool bHasPlayerController = false;
	FString PlayerControllerName;
	/** For the details footer only. */
	FString PawnName;
	TOptional<bool> bInputEnabled;

	// Step: mapping contexts (taken at the moment of the press)
	FInputXRayMappingSnapshot Mappings;

	// Step: action triggers, one sample per entry in Mappings.Fates
	TArray<FInputXRayActionSample> ActionSamples;

	// Step: bindings, one entry per entry in Mappings.Fates, filled when the press closes
	bool bBindingsChecked = false;
	TArray<FString> BindingNotes;
	TArray<bool> BindingListens;
};
