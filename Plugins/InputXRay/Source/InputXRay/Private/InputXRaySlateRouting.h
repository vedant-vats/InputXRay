// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Debugging/SlateDebugging.h"
#include "InputCoreTypes.h"

class SWidget;

/** One widget visit during Slate's routing of a key or mouse-button event. */
struct FInputXRayWidgetVisit
{
	/** PreviewKeyDown (tunnel, outermost first), KeyDown (bubble, innermost first), or the mouse equivalents. */
	FName Phase;
	/** Identity only. Never dereferenced: the widget may be gone by the time this is read. */
	const SWidget* Widget = nullptr;
	/** Every ancestor of the widget at the time of the visit, identity only. */
	TArray<const SWidget*> Ancestors;
	bool bHandled = false;
	/** Slate skipped this widget because it was disabled. */
	bool bDisabled = false;
	FString Description;
};

/** Everything Slate did with one key-down or mouse-button-down event. */
struct FInputXRayRoutingRecord
{
	FKey Key;
	uint32 UserIndex = 0;
	/** Debug name of the input preprocessor that consumed the event, if one did. */
	FString ConsumedByPreprocessor;
	bool bConsumedByPreprocessor = false;
	/** Every widget Slate offered the event to, in order. */
	TArray<FInputXRayWidgetVisit> Visits;
	/** Slate finished processing the event. */
	bool bComplete = false;
};

/**
 * Listens to Slate's own input-routing debug events (FSlateDebugging) and records, for every
 * key-down and mouse-button-down, which preprocessor or widget handled it.
 * Shared by all clients; alive while at least one client is.
 */
class FInputXRaySlateRouting
#if WITH_SLATE_DEBUGGING
	: public FSlateDebugging::IWidgetInputRoutingEvent
#endif
{
public:
	virtual ~FInputXRaySlateRouting() = default;

	static void AddUser();
	static void RemoveUser();
	static FInputXRaySlateRouting* Get();

	/** The record for the event Slate is processing right now, if it is a key/button down. */
	TSharedPtr<FInputXRayRoutingRecord> GetCurrentRecord() const;

	static bool IsAvailable() { return WITH_SLATE_DEBUGGING != 0; }

#if WITH_SLATE_DEBUGGING
	//~ FSlateDebugging::IWidgetInputRoutingEvent
	virtual void OnProcessInput(ESlateDebuggingInputEvent InputEventType, const FInputEvent& Event) override;
	virtual void OnPreProcessInput(ESlateDebuggingInputEvent InputEventType, const TCHAR* InputPrecessorName, bool bHandled) override;
	virtual void OnRouteInput(ESlateDebuggingInputEvent InputEventType, const FName& RoutedType) override {}
	virtual void OnInputEvent(ESlateDebuggingInputEvent InputEventType, const FReply& InReply, const TSharedPtr<SWidget>& HandlerWidget) override;
	virtual void OnInputRouted(ESlateDebuggingInputEvent InputEventType) override {}
	virtual void OnInputProcessed(ESlateDebuggingInputEvent InputEventType) override;
#endif

private:
	/** Slate can process an event while processing another, so keep a stack. Null entries are events we ignore. */
	TArray<TSharedPtr<FInputXRayRoutingRecord>> Stack;

	static FInputXRaySlateRouting* Instance;
	static int32 Users;
};
