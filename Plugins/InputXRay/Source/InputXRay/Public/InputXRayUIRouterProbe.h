// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Features/IModularFeature.h"
#include "InputCoreTypes.h"

class ULocalPlayer;
class UInputAction;

/** A UI action binding (for example a Common UI action) that listens for the pressed key. */
struct FInputXRayUIActionBinding
{
	/** Action name as the UI system knows it. */
	FString ActionName;

	/** The widget that registered the binding, described for people ("WBP_PauseMenu"). */
	FString WidgetDescription;

	/** Input mode the binding needs ("Menu", "Game", "All"). */
	FString InputModeName;

	/** True when the router's current input mode lets this binding run. */
	bool bAllowedInActiveMode = false;

	/** True when running the binding stops the key from going any further. */
	bool bConsumesInput = false;

	/** True for a binding that waits for the key to be held. */
	bool bIsHold = false;
	float HoldSeconds = 0.f;

	/** True when the binding listens for the press event (not release). */
	bool bListensForPress = false;

	/** True when the binding matched through an Enhanced Input action rather than a raw key. */
	bool bViaInputAction = false;
};

/** What a UI input router (such as Common UI's action router) was doing when the key arrived. */
struct FInputXRayUIRouterState
{
	bool bValid = false;

	/** Name shown to people, for example "Common UI action router". */
	FString RouterName;

	/** "Menu", "Game" or "All". */
	FString ActiveInputMode;

	/** Mouse capture mode the router asks the viewport for. */
	FString MouseCaptureMode;

	/** False when the router would block game input for any key it does not use itself. */
	bool bCanProcessNormalGameInput = true;

	/** True while the router is still rebuilding its widget tree (bindings may be missing). */
	bool bPendingTreeChange = false;

	/** Bindings that listen for this key, highest priority first as the router reports them. */
	TArray<FInputXRayUIActionBinding> MatchingBindings;
};

/**
 * Modular feature that lets an optional plugin explain a UI input router.
 * The InputXRayCommonUI plugin implements this for Common UI so the core plugin does not depend on Common UI.
 */
class IInputXRayUIRouterProbe : public IModularFeature
{
public:
	static FName GetModularFeatureName()
	{
		static const FName Name(TEXT("InputXRayUIRouterProbe"));
		return Name;
	}

	virtual ~IInputXRayUIRouterProbe() = default;

	/**
	 * Fills OutState for the given local player. Called on the game thread the moment a key goes down,
	 * before the viewport client sees it. Must not change any input state.
	 * @param MappedActions Enhanced Input actions mapped to this key, for bindings that match through an action.
	 * @return true when this probe knows the router this local player uses.
	 */
	virtual bool ProbeRouter(const ULocalPlayer& LocalPlayer, const FKey& Key, TConstArrayView<const UInputAction*> MappedActions, FInputXRayUIRouterState& OutState) const = 0;
};
