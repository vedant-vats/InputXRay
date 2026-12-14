// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#pragma once

#include "CoreMinimal.h"

class SWidget;
class UUserWidget;

namespace InputXRay
{
	/** The UMG user widget (Widget Blueprint instance) that owns this Slate widget, if any. */
	UUserWidget* FindOwningUserWidget(const SWidget* Widget);

	/** "SButton 'ResumeButton' in WBP_PauseMenu", or "SLevelViewport (editor)". */
	FString DescribeWidget(const SWidget* Widget);
}
