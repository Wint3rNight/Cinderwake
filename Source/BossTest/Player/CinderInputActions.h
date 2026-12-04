// The fight's Enhanced Input actions and its mapping context, made in code rather than as assets. Move and the two Looks
// are 2D axes (Look is the mouse, LookStick the right stick); the rest are buttons. The mapping context is built from
// the player's bindings (Settings/CinderBindings.h) plus the parts that don't change: the left stick moves, the mouse
// and the right stick turn the camera.
#pragma once

#include "CoreMinimal.h"
#include "Settings/CinderBindings.h"
#include "UObject/Object.h"
#include "CinderInputActions.generated.h"

class UInputAction;
class UInputMappingContext;

UCLASS()
class BOSSTEST_API UCinderInputActions : public UObject
{
	GENERATED_BODY()

public:
	UCinderInputActions();

	// The one set of actions, on the class default object, so they exist before anything asks for them.
	static const UCinderInputActions& Get();

	// The button action for a bindings entry (null for the move directions: they all feed Move).
	UInputAction* ButtonFor(ECinderAction Action) const;

	// Fills Context with these bindings' mappings, replacing what it had.
	void BuildContext(UInputMappingContext& Context, const FCinderBindings& Bindings) const;

	// How far the sticks must move before they count (the outer 0.8 of the range is rescaled to 0 to 1).
	static constexpr float StickDeadZone = 0.2f;

	UPROPERTY()
	TObjectPtr<UInputAction> Move;

	UPROPERTY()
	TObjectPtr<UInputAction> Look;

	UPROPERTY()
	TObjectPtr<UInputAction> LookStick;

	UPROPERTY()
	TObjectPtr<UInputAction> Light;

	UPROPERTY()
	TObjectPtr<UInputAction> Heavy;

	UPROPERTY()
	TObjectPtr<UInputAction> Guard;

	UPROPERTY()
	TObjectPtr<UInputAction> Dodge;

	UPROPERTY()
	TObjectPtr<UInputAction> Sprint;

	UPROPERTY()
	TObjectPtr<UInputAction> Heal;

	UPROPERTY()
	TObjectPtr<UInputAction> LockOn;
};
