#include "Patrol/PatrolGuard.h"

#include "Animation/AnimSingleNodeInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "BrainComponent.h"
#include "HomeworkCharacter.h"
#include "Kismet/GameplayStatics.h"
#include "Components/StaticMeshComponent.h"
#include "PCGComponent.h"
#include "PCGVolume.h"
#include "NavigationSystem.h"
#include "EngineUtils.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Animation/BlendSpace.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/TextRenderComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "UObject/ConstructorHelpers.h"

void APatrolGuardController::OnPossess(APawn* InPawn)
{
    Super::OnPossess(InPawn);
    const APatrolGuard* Guard = Cast<APatrolGuard>(InPawn);
    if (!Guard || !Guard->Behavior)
    {
        return;
    }

    UBlackboardComponent* Board = nullptr;
    if (UseBlackboard(Guard->Behavior->GetBlackboardAsset(), Board))
    {
        Board->SetValueAsVector(TEXT("Home"), Guard->GetActorLocation());
        RunBehaviorTree(Guard->Behavior);
    }
}

APatrolGuard::APatrolGuard()
{
    AIControllerClass = APatrolGuardController::StaticClass();
    AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
    bUseControllerRotationYaw = false;
    PrimaryActorTick.bCanEverTick = true;
    GetCharacterMovement()->bOrientRotationToMovement = true;
    GetCharacterMovement()->RotationRate = FRotator(0, 480, 0);
    GetMesh()->SetRelativeLocation(FVector(0, 0, -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()));
    GetMesh()->SetRelativeRotation(FRotator(0, -90, 0));

    static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshAsset(
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple"));
    static ConstructorHelpers::FObjectFinder<UBlendSpace> Locomotion(
        TEXT("/Game/Characters/Mannequins/Anims/Unarmed/BS_Idle_Walk_Run"));
    if (MeshAsset.Succeeded())
    {
        GetMesh()->SetSkeletalMeshAsset(MeshAsset.Object);
    }
    if (Locomotion.Succeeded())
    {
        LocomotionBlendSpace = Locomotion.Object;
    }

    StateLabel = CreateDefaultSubobject<UTextRenderComponent>(TEXT("StateLabel"));
    StateLabel->SetupAttachment(GetRootComponent());
    StateLabel->SetRelativeLocation(FVector(0, 0, 135));
    StateLabel->SetHorizontalAlignment(EHTA_Center);
    StateLabel->SetWorldSize(23);
    ShowState(TEXT("PATROL"), FColor::Cyan, 245);
}

void APatrolGuard::BeginPlay()
{
    Super::BeginPlay();
    // The saved night map predates runtime scatter. Refresh the navigation octree
    // after PCG has registered the final instance transforms.
    for (TActorIterator<APCGVolume> It(GetWorld()); !bReturned && It; ++It)
    {
        if (auto* PCG = It->FindComponentByClass<UPCGComponent>())
        {
            auto Refresh = [](UPCGComponent* Component)
            {
                if (auto* Nav = UNavigationSystemV1::GetCurrent(Component->GetWorld()))
                {
                    TInlineComponentArray<UInstancedStaticMeshComponent*> Instances(Component->GetOwner());
                    for (auto* ISM : Instances)
                    {
                        if (!ISM->ComponentHasTag(TEXT("PCG Generated Component"))) continue;
                        ISM->SetCanEverAffectNavigation(true);
                        FNavigationSystem::UpdateComponentData(*ISM);
                    }
                    Nav->Build();
                }
            };
            PCG->OnPCGGraphGeneratedDelegate.AddWeakLambda(this, Refresh);
            if (It->FindComponentByClass<UInstancedStaticMeshComponent>()) Refresh(PCG);
        }
    }
    if (GhostMaterial)
    {
        Spirit = UMaterialInstanceDynamic::Create(GhostMaterial, this);
        for (int32 Index = 0; Index < GetMesh()->GetNumMaterials(); ++Index)
            GetMesh()->SetMaterial(Index, Spirit);
        GetMesh()->SetCastShadow(false);
        Shroud=NewObject<UStaticMeshComponent>(this);
        Shroud->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Game/PatrolDepot/SM_NightWraith.SM_NightWraith")));
        Shroud->SetupAttachment(GetRootComponent());
        Shroud->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Shroud->SetCanEverAffectNavigation(false);
        Shroud->SetCastShadow(false);
        Shroud->SetMaterial(0,Spirit);
        Shroud->RegisterComponent();
        GetMesh()->SetHiddenInGame(true);
    }
    if (LocomotionBlendSpace)
    {
        GetMesh()->PlayAnimation(LocomotionBlendSpace, true);
        GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    }
}

void APatrolGuard::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    if (Shroud)
    {
        const double T=GetWorld()->GetTimeSeconds();
        Shroud->SetRelativeLocationAndRotation(FVector(0,0,9+6*FMath::Sin(T*2.35)),
            FRotator(-GetVelocity().Size2D()*.018,4*FMath::Sin(T*1.6),3*FMath::Cos(T*2)));
    }
    if (Health <= 0)
    {
        Dissolve += DeltaSeconds / 1.6f;
        if (Spirit) Spirit->SetScalarParameterValue(TEXT("Dissolve"), Dissolve);
        if (Dissolve >= 1)
        {
            if (auto* Hero=Cast<AHomeworkCharacter>(UGameplayStatics::GetPlayerPawn(this,0)))
                Hero->ScheduleSpirit(Behavior,GhostMaterial);
            Destroy();
        }
        return;
    }
    if (bExposed)
    {
        Health = FMath::Max(0.f, Health - DeltaSeconds * 25.f);
        if (Spirit) Spirit->SetScalarParameterValue(TEXT("Burn"), 1 - Health / 100);
        StateLabel->SetText(FText::FromString(FString::Printf(TEXT("BURN  %d HP"), FMath::CeilToInt(Health))));
        if (Health <= 0)
        {
            StateLabel->SetVisibility(false);
            SetActorEnableCollision(false);
            GetCharacterMovement()->DisableMovement();
            if (auto* AI = Cast<AAIController>(GetController()))
                if (auto* Brain = AI->GetBrainComponent()) Brain->StopLogic(TEXT("Banished"));
            return;
        }
    }

    // The guard orients toward its movement, so use the forward samples of the blend space.
    if (UAnimSingleNodeInstance* Animation = GetMesh()->GetSingleNodeInstance())
    {
        const UBlendSpace* Locomotion = Cast<UBlendSpace>(Animation->GetCurrentAsset());
        if (Locomotion)
        {
            const int32 SpeedAxis = Locomotion->GetBlendParameter(0).DisplayName == TEXT("Speed") ? 0 : 1;
            const FBlendParameter& SpeedRange = Locomotion->GetBlendParameter(SpeedAxis);
            FVector BlendPosition = FVector::ZeroVector;
            BlendPosition[SpeedAxis] = FMath::Clamp(GetVelocity().Size2D(), SpeedRange.Min, SpeedRange.Max);
            Animation->SetBlendSpacePosition(BlendPosition);
        }
    }

    const APlayerController* Player = GetWorld()->GetFirstPlayerController();
    if (Player && Player->IsLocalController())
    {
        FVector Camera;
        FRotator View;
        Player->GetPlayerViewPoint(Camera, View);
        StateLabel->SetWorldRotation((Camera - StateLabel->GetComponentLocation()).Rotation());
    }
}

void APatrolGuard::ShowState(const TCHAR* Label, FColor Color, float Speed)
{
    StateLabel->SetText(FText::FromString(Label));
    StateLabel->SetTextRenderColor(Color);
    GetCharacterMovement()->MaxWalkSpeed = Speed;
}
