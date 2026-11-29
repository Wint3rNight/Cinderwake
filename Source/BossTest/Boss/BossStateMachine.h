// The one place that owns the boss's state. Other code asks for a change with a priority; this checks whether it's
// allowed, keeps a log of every request, and times out any state that runs too long so he can never get stuck.
#pragma once

#include "CoreMinimal.h"

enum class EBossState : uint8 { Intro, Evaluate, Approach, Turn, Neutral, Attack, Stagger, Paused, Dead, CastBroken, Circle, Reposition, Posture, Reading, Dormant, Transformation };

// Higher wins. A request needs at least the priority his current state holds.
enum class EBossPriority : uint8 { Decision, Recovery, CommittedAttack, Stagger, Scripted, Transformation, Death };

struct FBossRequestRecord
{
	EBossState From = EBossState::Intro;
	EBossState To = EBossState::Intro;
	EBossPriority Priority = EBossPriority::Decision;
	bool bAccepted = false;
	FString Reason;
	double Time = 0.0;
};

class BOSSTEST_API FBossStateMachine
{
public:
	static constexpr int32 HistorySize = 16;

	// Timeout < 0 uses the state's default. Returns whether the request was accepted.
	bool Request(EBossState To, EBossPriority Priority, const FString& Reason, float Timeout = -1.f);
	// The current state ending on its own (attack over, stagger over). Only checks that the change is allowed, not priority.
	// If an attack ends this way and a safe-point request is waiting, that plays instead.
	bool Complete(EBossState To, const FString& Reason, float Timeout = -1.f);
	// Asks for a change at the next safe moment: when the attack recovers or ends if he's attacking, otherwise right now.
	// A lower-priority request never replaces one that's already waiting.
	void RequestAtSafePoint(EBossState To, EBossPriority Priority, const FString& Reason, float Timeout = -1.f);
	bool HasPendingSafePoint() const { return bHasPending; }
	// Called on every transition: accepted requests, completions, safe points and timeouts.
	TFunction<void(EBossState From, EBossState To)> OnTransition;
	// Called for every record: accepted, rejected, queued and timed out (the log).
	TFunction<void(const FBossRequestRecord& Record, bool bTimeout)> OnRecord;
	int32 GetTimeoutCount() const { return TimeoutCount; }
	// While an attack recovers, a stagger can interrupt it but a new decision still can't.
	void SetAttackRecovering(bool bRecovering);
	// Moves on to the next attack in a combo, as a fresh commitment. If a safe-point request is waiting, that plays
	// instead and this returns false.
	bool NextStep(const FString& Reason, float Timeout = -1.f);
	// Advances the state's clock. Returns true when a timeout fired: it's recorded and he goes back to Evaluate.
	bool Tick(float Dt);
	void Reset(float IntroTimeout = -1.f);   // back to the intro, with the log cleared
	void ResetDormant();                     // back to before the fight: nothing leaves Dormant but Complete(Intro)

	EBossState GetState() const { return State; }
	float GetStateTime() const { return StateTime; }
	// How long the current state may run before it times out, counted from its start.
	void SetTimeout(float InTimeout) { Timeout = InTimeout; }
	float GetTimeout() const { return Timeout; }
	EBossPriority GetHeldPriority() const;
	const TArray<FBossRequestRecord>& GetHistory() const { return History; }

	static const TCHAR* StateName(EBossState S);
	static const TCHAR* PriorityName(EBossPriority P);
	static bool IsLegal(EBossState From, EBossState To);
	static float DefaultTimeout(EBossState S);

private:
	void Record(EBossState From, EBossState To, EBossPriority Priority, bool bAccepted, const FString& Reason, bool bTimeout = false);
	void Enter(EBossState To, float InTimeout);
	bool PlayPending(const FString& Why);

	struct FPending
	{
		EBossState To = EBossState::Evaluate;
		EBossPriority Priority = EBossPriority::Decision;
		FString Reason;
		float Timeout = -1.f;
	};
	FPending Pending;
	int32 TimeoutCount = 0;
	bool bHasPending = false;

	EBossState State = EBossState::Intro;
	float StateTime = 0.f;
	float Timeout = 10.f;
	bool bAttackRecovering = false;
	double Clock = 0.0;
	TArray<FBossRequestRecord> History;
};
