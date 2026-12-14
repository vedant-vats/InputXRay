// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "InputXRaySubsystem.generated.h"

class FInputXRayKeyProcessor;
class SViewport;
class UGameViewportClient;
struct FInputXRayPressWork;
struct FInputEvent;
struct FKeyEvent;
struct FPointerEvent;
struct FInputKeyEventArgs;

/**
 * One per game instance, so one per play-in-editor client.
 * Owns that client's input preprocessor and follows each key press until it fires an action
 * or something stops it. Only active inside the editor.
 */
UCLASS()
class INPUTXRAY_API UInputXRaySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	//~ USubsystem
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** "Server", "Client 1", "Game"... */
	FString GetClientLabel() const;
	UGameViewportClient* GetViewportClient() const;
	TSharedPtr<SViewport> GetViewportWidget() const;

	/** Called by this client's preprocessor for every key event in the application. */
	void HandleRawKey(const FKeyEvent& Event, bool bDown);
	/** Called by this client's preprocessor for every mouse button event in the application. */
	void HandleRawMouseButton(const FPointerEvent& Event, bool bDown);

private:
	void HandleRawButton(const FKey& Key, const FInputEvent& Event, bool bDown, bool bClientHasFocus, bool bIsMouse);
	bool Tick(float DeltaTime);
	void Analyze(FInputXRayPressWork& Work) const;
	/** Finishes a press. Bindings are skipped during shutdown, when the world may already be gone. */
	void ClosePress(FInputXRayPressWork& Work, bool bCheckBindings = true);

	/** Collects what the game did with an open press this frame. */
	void SampleGameState(FInputXRayPressWork& Work) const;

	/** The player controller that owns the input device a press came from. */
	class APlayerController* FindPlayerController(const FInputXRayPressWork& Work) const;

	/** Subscribes to the viewport client's OnInputKey event once the client exists. */
	void BindViewportClient();
	void UnbindViewportClient();
	void HandleViewportInputKey(const FInputKeyEventArgs& EventArgs);

	/** True when no game viewport in this process is going to receive the event for this user. */
	static bool NoGameViewportHasFocus(uint32 UserIndex);
	/** True for the alive client with the lowest PIE instance; that client reports keys no game window received. */
	bool IsLowestClient() const;

	TSharedPtr<FInputXRayKeyProcessor> Processor;
	FTSTicker::FDelegateHandle TickHandle;
	TArray<TSharedPtr<FInputXRayPressWork>> OpenPresses;

	TWeakObjectPtr<UGameViewportClient> BoundViewportClient;
	FDelegateHandle ViewportInputKeyHandle;
};
