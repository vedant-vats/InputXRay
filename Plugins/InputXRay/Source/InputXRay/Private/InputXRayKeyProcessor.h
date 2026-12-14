// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Application/IInputProcessor.h"
#include "UObject/WeakObjectPtr.h"

class UInputXRaySubsystem;

/**
 * A passive Slate input preprocessor, one per play-in-editor client.
 * It sees every key and mouse button before widgets and the game do, reports them to its
 * client's subsystem and never consumes anything (every handler returns false).
 */
class FInputXRayKeyProcessor : public IInputProcessor
{
public:
	explicit FInputXRayKeyProcessor(UInputXRaySubsystem* InOwner);

	static const TCHAR* DebugName;

	//~ IInputProcessor
	virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override {}
	virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override;
	virtual bool HandleKeyUpEvent(FSlateApplication& SlateApp, const FKeyEvent& InKeyEvent) override;
	virtual bool HandleMouseButtonDownEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseButtonUpEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& SlateApp, const FPointerEvent& MouseEvent) override;
	virtual const TCHAR* GetDebugName() const override { return DebugName; }

private:
	TWeakObjectPtr<UInputXRaySubsystem> Owner;
};
