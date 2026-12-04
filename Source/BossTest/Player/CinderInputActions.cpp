#include "Player/CinderInputActions.h"

#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"

UCinderInputActions::UCinderInputActions()
{
	auto Make = [this](const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* Action = CreateDefaultSubobject<UInputAction>(Name);
		Action->ValueType = Type;
		return Action;
	};
	Move = Make(TEXT("Move"), EInputActionValueType::Axis2D);
	Look = Make(TEXT("Look"), EInputActionValueType::Axis2D);
	LookStick = Make(TEXT("LookStick"), EInputActionValueType::Axis2D);
	Light = Make(TEXT("Light"), EInputActionValueType::Boolean);
	Heavy = Make(TEXT("Heavy"), EInputActionValueType::Boolean);
	Guard = Make(TEXT("Guard"), EInputActionValueType::Boolean);
	Dodge = Make(TEXT("Dodge"), EInputActionValueType::Boolean);
	Sprint = Make(TEXT("Sprint"), EInputActionValueType::Boolean);
	Heal = Make(TEXT("Heal"), EInputActionValueType::Boolean);
	LockOn = Make(TEXT("LockOn"), EInputActionValueType::Boolean);
}

const UCinderInputActions& UCinderInputActions::Get()
{
	return *GetDefault<UCinderInputActions>();
}

UInputAction* UCinderInputActions::ButtonFor(ECinderAction Action) const
{
	switch (Action)
	{
	case ECinderAction::Light: return Light;
	case ECinderAction::Heavy: return Heavy;
	case ECinderAction::Guard: return Guard;
	case ECinderAction::Dodge: return Dodge;
	case ECinderAction::Sprint: return Sprint;
	case ECinderAction::Heal: return Heal;
	case ECinderAction::LockOn: return LockOn;
	default: return nullptr;
	}
}

void UCinderInputActions::BuildContext(UInputMappingContext& Context, const FCinderBindings& Bindings) const
{
	Context.UnmapAll();

	// A direction key gives 1 on X. Forward moves it onto Y (a swizzle); back and left flip its sign.
	auto MapDirection = [&](ECinderAction Direction, bool bOntoY, bool bNegate)
	{
		for (const EBindSlot Slot : { EBindSlot::Key, EBindSlot::AltKey })
		{
			const FKey& Key = Bindings.Get(Direction, Slot);
			if (!Key.IsValid())
			{
				continue;
			}
			FEnhancedActionKeyMapping& Mapping = Context.MapKey(Move, Key);
			if (bOntoY)
			{
				Mapping.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(&Context)); // YXZ by default
			}
			if (bNegate)
			{
				Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(&Context));
			}
		}
	};
	MapDirection(ECinderAction::MoveForward, true, false);
	MapDirection(ECinderAction::MoveBack, true, true);
	MapDirection(ECinderAction::MoveRight, false, false);
	MapDirection(ECinderAction::MoveLeft, false, true);

	auto MapStick = [&](UInputAction* Action, const FKey& Stick)
	{
		UInputModifierDeadZone* DeadZone = NewObject<UInputModifierDeadZone>(&Context);
		DeadZone->LowerThreshold = StickDeadZone;
		DeadZone->UpperThreshold = 1.f;
		Context.MapKey(Action, Stick).Modifiers.Add(DeadZone);
	};
	MapStick(Move, EKeys::Gamepad_Left2D);
	MapStick(LookStick, EKeys::Gamepad_Right2D);
	Context.MapKey(Look, EKeys::Mouse2D);

	for (int32 A = 0; A < FCinderBindings::NumActions; ++A)
	{
		UInputAction* Button = ButtonFor(static_cast<ECinderAction>(A));
		if (!Button)
		{
			continue;
		}
		for (int32 S = 0; S < FCinderBindings::NumSlots; ++S)
		{
			const FKey& Key = Bindings.Get(static_cast<ECinderAction>(A), static_cast<EBindSlot>(S));
			if (Key.IsValid())
			{
				Context.MapKey(Button, Key);
			}
		}
	}
}
