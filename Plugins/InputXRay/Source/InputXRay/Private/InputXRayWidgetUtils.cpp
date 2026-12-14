// Copyright (c) Input X-Ray contributors. MIT License, see LICENSE.

#include "InputXRayWidgetUtils.h"

#include "Blueprint/UserWidget.h"
#include "Slate/SObjectWidget.h"
#include "Types/ReflectionMetadata.h"
#include "Widgets/SWidget.h"

namespace InputXRay
{
	static const FName NAME_SObjectWidget(TEXT("SObjectWidget"));

	UUserWidget* FindOwningUserWidget(const SWidget* Widget)
	{
		if (!Widget)
		{
			return nullptr;
		}

		// Walk up the live parent chain until we hit the SObjectWidget that hosts a UUserWidget.
		if (Widget->GetType() == NAME_SObjectWidget)
		{
			return static_cast<const SObjectWidget*>(Widget)->GetWidgetObject();
		}

		TSharedPtr<SWidget> Current = Widget->GetParentWidget();
		while (Current.IsValid())
		{
			if (Current->GetType() == NAME_SObjectWidget)
			{
				return StaticCastSharedPtr<SObjectWidget>(Current)->GetWidgetObject();
			}
			Current = Current->GetParentWidget();
		}
		return nullptr;
	}

	FString DescribeWidget(const SWidget* Widget)
	{
		if (!Widget)
		{
			return TEXT("nothing");
		}

		FString Result = Widget->GetTypeAsString();

		// UMG widgets carry reflection metadata with the designer name (for example "ResumeButton").
		if (TSharedPtr<FReflectionMetaData> Meta = Widget->GetMetaData<FReflectionMetaData>())
		{
			if (!Meta->Name.IsNone())
			{
				Result += FString::Printf(TEXT(" '%s'"), *Meta->Name.ToString());
			}
		}

		if (const UUserWidget* Owner = FindOwningUserWidget(Widget))
		{
			FString OwnerName = Owner->GetClass()->GetName();
			OwnerName.RemoveFromEnd(TEXT("_C"));
			Result += FString::Printf(TEXT(" in %s"), *OwnerName);
		}
		return Result;
	}
}
