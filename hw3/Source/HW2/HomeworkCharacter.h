#pragma once

#include "CoreMinimal.h"
#include "HW2Character.h"
#include "HomeworkCharacter.generated.h"

class AHUD;
class UCanvas;
class UInputAction;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FHomeworkInteractionSignature);

/** Homework extension of the template character; camera and basic input stay in the base. */
UCLASS()
class HW2_API AHomeworkCharacter : public AHW2Character
{
    GENERATED_BODY()

public:
    AHomeworkCharacter();
    virtual void Tick(float DeltaSeconds) override;
    virtual void UnPossessed() override;

    UPROPERTY(BlueprintAssignable, Category="Homework|Interaction")
    FHomeworkInteractionSignature OnInteraction;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Homework|Sprint")
    bool bIsSprinting = false;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Homework|Stamina")
    float Stamina = 100.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Homework|Sprint", meta=(ClampMin="1"))
    float WalkSpeed = 500.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Homework|Sprint", meta=(ClampMin="1"))
    float SprintSpeed = 900.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Homework|Stamina", meta=(ClampMin="1"))
    float MaxStamina = 100.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Homework|Stamina", meta=(ClampMin="0"))
    float StaminaDrainRate = 25.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Homework|Stamina", meta=(ClampMin="0"))
    float StaminaRegenRate = 20.0f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Homework|Stamina", meta=(ClampMin="0"))
    float StaminaRegenDelay = 0.8f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Homework|Stamina", meta=(ClampMin="0"))
    float MinimumSprintStamina = 20.0f;

    UFUNCTION(BlueprintPure, Category="Homework|Stamina")
    float GetStaminaFraction() const;

    UFUNCTION(BlueprintPure, Category="Homework|Stamina")
    bool IsExhaustedUntilRelease() const { return bExhaustedUntilRelease; }

    UFUNCTION(BlueprintCallable, Category="Homework|Input")
    void StartSprint();

    UFUNCTION(BlueprintCallable, Category="Homework|Input")
    void StopSprint();

    UFUNCTION(BlueprintCallable, Category="Homework|Input")
    void Interact();
    void ToggleTorch();
    void ScheduleSpirit(class UBehaviorTree* Tree,class UMaterialInterface* Material);
    float LightReach() const;
    bool IsSheltered(float Range = 320.f) const;
    float GetFuel() const { return Fuel; }
    void ShowPatrolNotice(const FText& Message, FLinearColor Accent);

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Homework|Input")
    TObjectPtr<UInputAction> SprintAction;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Homework|Input")
    TObjectPtr<UInputAction> InteractAction;

private:
    UPROPERTY() TObjectPtr<class UPointLightComponent> TorchLight;
    UPROPERTY() TObjectPtr<class UStaticMeshComponent> Ember;
    UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> Glow;
    UPROPERTY() TObjectPtr<class UInputMappingContext> TorchContext;
    UPROPERTY() TObjectPtr<UInputAction> TorchAction;
    UPROPERTY() TArray<TObjectPtr<AActor>> Beacons;
    UFUNCTION() void Refuel();
    void UpdateTorch();
    UPROPERTY() TObjectPtr<UBehaviorTree> NextTree;
    UPROPERTY() TObjectPtr<UMaterialInterface> NextMaterial;
    FTimerHandle ReturnTimer;
    void ReturnSpirit();
    void EquipFieldKit();
    void PoseFieldKit();
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Kit;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Shaft;
    FDelegateHandle PoseHandle;
    float Lift=0;
    float Stride=0;
    static constexpr float Capacity = 45.f;
    float Fuel = Capacity;
    bool bLit = false;

    struct FHudNotice
    {
        FText Message;
        FLinearColor Accent = FLinearColor::White;
        double ExpiresAt = 0;
    };

    void DrawNotices(AHUD* HUD, UCanvas* Canvas);
    void SetSprinting(bool bNewSprinting);
    FHudNotice PatrolNotice;
    FHudNotice InteractionNotice;
    bool bSprintHeld = false;
    bool bExhaustedUntilRelease = false;
    float TimeSinceSprint = 0.0f;
};
