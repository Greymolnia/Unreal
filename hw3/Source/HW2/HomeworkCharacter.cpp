#include "HomeworkCharacter.h"
#include "CanvasItem.h"
#include "Patrol/PatrolGuard.h"
#include "BehaviorTree/BehaviorTree.h"
#include "NavigationSystem.h"
#include "TimerManager.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/HUD.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HW2.h"

AHomeworkCharacter::AHomeworkCharacter()
{
    PrimaryActorTick.bCanEverTick = true;
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Rod(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Ball(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    Shaft = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TorchHandle"));
    Shaft->SetupAttachment(GetRootComponent());
    Shaft->SetStaticMesh(Rod.Object);
    Shaft->SetRelativeLocation(FVector(22,42,18));
    Shaft->SetRelativeScale3D(FVector(.055,.055,.52));
    Shaft->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Ember = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TorchEmber"));
    Ember->SetupAttachment(GetRootComponent());
    Ember->SetStaticMesh(Ball.Object);
    Ember->SetRelativeLocation(FVector(22,42,50));
    Ember->SetRelativeScale3D(FVector(.15,.15,.27));
    Ember->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Ember->SetCastShadow(false);
    TorchLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("TorchLight"));
    TorchLight->SetupAttachment(GetRootComponent());
    TorchLight->SetRelativeLocation(FVector(22,42,57));
    TorchLight->SetIntensityUnits(ELightUnits::Candelas);
    TorchLight->SetLightColor(FLinearColor(1,.38f,.085f));
    TorchLight->SetVisibility(false);
}

void AHomeworkCharacter::BeginPlay()
{
    Super::BeginPlay();
    GetCameraBoom()->SocketOffset=FVector(0,-75,20);
    EquipFieldKit();
    TArray<AActor*> Found;
    UGameplayStatics::GetAllActorsWithTag(this, TEXT("DepotFire"), Found);
    for (AActor* Fire : Found) Beacons.Add(Fire);
    OnInteraction.AddUniqueDynamic(this, &AHomeworkCharacter::Refuel);
    if (auto* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/PatrolDepot/M_Ember.M_Ember")))
        Glow = Ember->CreateDynamicMaterialInstance(0, Mat);
    UpdateTorch();
    MaxStamina = FMath::Max(1.0f, MaxStamina);
    Stamina = MaxStamina;
    AHUD::OnHUDPostRender.AddUObject(this, &AHomeworkCharacter::DrawNotices);
    SetSprinting(false);
}

void AHomeworkCharacter::EndPlay(const EEndPlayReason::Type Reason)
{
    GetWorldTimerManager().ClearTimer(ReturnTimer);
    if (PoseHandle.IsValid()) GetMesh()->UnregisterOnBoneTransformsFinalizedDelegate(PoseHandle);
    OnInteraction.RemoveDynamic(this, &AHomeworkCharacter::Refuel);
    AHUD::OnHUDPostRender.RemoveAll(this);
    Super::EndPlay(Reason);
}

void AHomeworkCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
    Super::SetupPlayerInputComponent(PlayerInputComponent);
    if (UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PlayerInputComponent))
    {
        if (!TorchContext)
        {
            TorchContext = NewObject<UInputMappingContext>(this);
            TorchAction = NewObject<UInputAction>(this, TEXT("IA_Torch"));
            TorchAction->ValueType = EInputActionValueType::Boolean;
            TorchContext->MapKey(TorchAction, EKeys::F);
        }
        if (auto* PC = Cast<APlayerController>(GetController()))
            if (auto* Sub = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
                Sub->AddMappingContext(TorchContext, 1);
        Input->BindAction(TorchAction, ETriggerEvent::Started, this, &AHomeworkCharacter::ToggleTorch);
        if (ensureMsgf(SprintAction, TEXT("Assign IA_Sprint in BP_ThirdPersonCharacter")))
        {
            Input->BindAction(SprintAction, ETriggerEvent::Started, this, &AHomeworkCharacter::StartSprint);
            Input->BindAction(SprintAction, ETriggerEvent::Completed, this, &AHomeworkCharacter::StopSprint);
            Input->BindAction(SprintAction, ETriggerEvent::Canceled, this, &AHomeworkCharacter::StopSprint);
        }
        if (ensureMsgf(InteractAction, TEXT("Assign IA_Interact in BP_ThirdPersonCharacter")))
        {
            Input->BindAction(InteractAction, ETriggerEvent::Started, this, &AHomeworkCharacter::Interact);
        }
    }
}

void AHomeworkCharacter::SetSprinting(bool bNewSprinting)
{
    bIsSprinting = bNewSprinting;
    GetCharacterMovement()->MaxWalkSpeed = bIsSprinting ? SprintSpeed : WalkSpeed;
}

void AHomeworkCharacter::StartSprint()
{
    // Exhaustion requires releasing Shift; regeneration alone never restarts sprint.
    bSprintHeld = true;
    if (!bExhaustedUntilRelease && Stamina > 0.0f
        && Stamina >= FMath::Clamp(MinimumSprintStamina, 0.0f, MaxStamina))
    {
        SetSprinting(true);
        TimeSinceSprint = 0.0f;
    }
}

void AHomeworkCharacter::StopSprint()
{
    bSprintHeld = false;
    bExhaustedUntilRelease = false;
    SetSprinting(false);
}

void AHomeworkCharacter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Lift=FMath::FInterpTo(Lift,bLit ? 1.f : 0.f,DeltaSeconds,7.f);
    Stride=FMath::FInterpTo(Stride,FMath::Clamp(float(GetVelocity().Size2D()/900.),0.f,1.f),DeltaSeconds,6.f);
    const float Step = FMath::Max(0.0f, DeltaSeconds);
    if (bLit)
    {
        Fuel = FMath::Max(0.f, Fuel - Step);
        bLit = Fuel > 0;
        UpdateTorch();
    }
    if (bIsSprinting)
    {
        Stamina = FMath::Clamp(Stamina - FMath::Max(0.0f, StaminaDrainRate) * Step, 0.0f, MaxStamina);
        TimeSinceSprint = 0.0f;
        if (Stamina <= 0.0f)
        {
            bExhaustedUntilRelease = bSprintHeld;
            SetSprinting(false);
        }
    }
    else
    {
        // Only the portion of a frame after the delay contributes to recovery.
        const float Delay = FMath::Max(0.0f, StaminaRegenDelay);
        const float PreviousRecoveryTime = FMath::Max(0.0f, TimeSinceSprint - Delay);
        TimeSinceSprint += Step;
        const float RecoveryStep = FMath::Max(0.0f, TimeSinceSprint - Delay) - PreviousRecoveryTime;
        Stamina = FMath::Clamp(Stamina + FMath::Max(0.0f, StaminaRegenRate) * RecoveryStep, 0.0f, MaxStamina);
    }
}

void AHomeworkCharacter::UnPossessed()
{
    StopSprint();
    Super::UnPossessed();
}

void AHomeworkCharacter::Interact()
{

    InteractionNotice = {
        NSLOCTEXT("DepotHUD", "Interaction", "Interaction triggered"),
        FLinearColor(0.16f, 0.86f, 0.70f), GetWorld()->GetTimeSeconds() + 2.5
    };
    OnInteraction.Broadcast();
}

bool AHomeworkCharacter::IsSheltered(float Range) const
{
    for (AActor* Fire : Beacons)
        if (IsValid(Fire) && FVector::Dist2D(GetActorLocation(), Fire->GetActorLocation()) <= Range)
            return true;
    return false;
}

void AHomeworkCharacter::Refuel()
{
    if (!IsSheltered(180)) return;
    Fuel = Capacity;
    UpdateTorch();
    InteractionNotice.Message = FText::FromString(TEXT("Torch refilled"));
}

void AHomeworkCharacter::ToggleTorch()
{
    bLit = !bLit && Fuel > 0;
    UpdateTorch();
}

float AHomeworkCharacter::LightReach() const
{
    return bLit ? 240.f + 360.f * Fuel / Capacity : 0.f;
}

void AHomeworkCharacter::UpdateTorch()
{
    Ember->SetVisibility(bLit);
    TorchLight->SetVisibility(bLit);
    TorchLight->SetAttenuationRadius(FMath::Max(1.f, LightReach()));
    TorchLight->SetIntensity(16.f * Fuel / Capacity);
    if (Glow) Glow->SetScalarParameterValue(TEXT("Heat"), bLit ? 2 + 9 * Fuel / Capacity : 0);
}

void AHomeworkCharacter::ShowPatrolNotice(const FText& Message, FLinearColor Accent)
{
    PatrolNotice = { Message, Accent, GetWorld()->GetTimeSeconds() + 3.2 };
}

void AHomeworkCharacter::DrawNotices(AHUD* HUD, UCanvas* Canvas)
{
    if (!Canvas || HUD->GetOwningPawn() != this)
    {
        return;
    }

    const float X0 = 26, Y0 = Canvas->ClipY - 66;
    const FLinearColor Gold(1,.48f,.1f);
    FCanvasTileItem Back(FVector2D(X0-10,Y0-8),FVector2D(250,46),FLinearColor(.012f,.024f,.044f));
    Canvas->DrawItem(Back);
    FCanvasTileItem Bar(FVector2D(X0,Y0+23),FVector2D(230*Fuel/Capacity,4),Gold);
    Canvas->DrawItem(Bar);
    const FString Caption = FString::Printf(TEXT("[F] %s  %02ds   %s"), bLit ? TEXT("ON") : TEXT("OFF"),
        FMath::CeilToInt(Fuel), IsSheltered(180) ? TEXT("[E] REFILL") : IsSheltered() ? TEXT("SAFE") : TEXT(""));
    FCanvasTextItem Info(FVector2D(X0,Y0),FText::FromString(Caption),GEngine->GetMediumFont(),Gold);
    Canvas->DrawItem(Info);

    constexpr float Margin = 20.0f;
    constexpr float CardHeight = 42.0f;
    float Y = Canvas->ClipX >= 780.0f ? Margin : 240.0f;
    const double Now = GetWorld()->GetTimeSeconds();
    for (const FHudNotice* Notice : { &PatrolNotice, &InteractionNotice })
    {
        if (Now >= Notice->ExpiresAt)
        {
            continue;
        }

        UFont* Font = GEngine->GetMediumFont();
        float TextWidth = 0;
        float TextHeight = 0;
        Canvas->StrLen(Font, Notice->Message.ToString(), TextWidth, TextHeight);
        const float Width = TextWidth + 38.0f;
        const float X = FMath::Max(10.0f, Canvas->ClipX - Margin - Width);

        FCanvasTileItem Panel(FVector2D(X, Y), FVector2D(Width, CardHeight),
            FLinearColor(0.018f, 0.041f, 0.057f, 0.94f));
        Panel.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(Panel);
        FCanvasTileItem Stripe(FVector2D(X, Y), FVector2D(4, CardHeight), Notice->Accent);
        Canvas->DrawItem(Stripe);
        FCanvasTextItem Text(FVector2D(X + 17, Y + (CardHeight - TextHeight) * 0.5f),
            Notice->Message, Font, FLinearColor::White);
        Canvas->DrawItem(Text);
        Y += CardHeight + 8;
    }
}

float AHomeworkCharacter::GetStaminaFraction() const
{
    return MaxStamina > 0.0f ? FMath::Clamp(Stamina / MaxStamina, 0.0f, 1.0f) : 0.0f;
}

void AHomeworkCharacter::EquipFieldKit()
{
    auto Asset=[](const TCHAR* Name)
    {
        const FString Path=FString::Printf(TEXT("/Game/PatrolDepot/SM_Night%s.SM_Night%s"),Name,Name);
        return LoadObject<UStaticMesh>(nullptr,*Path);
    };
    const TCHAR* Pieces[]={TEXT("Jacket"),TEXT("Head"),
        TEXT("Sleeve"),TEXT("Cuff"),TEXT("Glove"),TEXT("Thigh"),TEXT("Shin"),TEXT("Boot"),
        TEXT("Sleeve"),TEXT("Cuff"),TEXT("Glove"),TEXT("Thigh"),TEXT("Shin"),TEXT("Boot")};
    for (auto Name:Pieces)
    {
        auto* Part=NewObject<UStaticMeshComponent>(this);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCanEverAffectNavigation(false);
        Part->SetStaticMesh(Asset(Name));
        Part->SetupAttachment(GetRootComponent());
        Part->RegisterComponent();
        Kit.Add(Part);
    }
    // The animation blueprint still drives the skeleton, including jumps and landings.
    GetMesh()->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    GetMesh()->SetHiddenInGame(true);
    Shaft->SetCastShadow(false);
    Shaft->SetStaticMesh(Asset(TEXT("Handle")));
    // A very short blue rim keeps the backpack readable without lighting the lane.
    auto* Rim=NewObject<UPointLightComponent>(this);
    Rim->SetupAttachment(GetRootComponent());
    Rim->SetRelativeLocation(FVector(-82,-28,57));
    Rim->SetIntensityUnits(ELightUnits::Candelas);
    Rim->SetIntensity(.6f);
    Rim->SetAttenuationRadius(112);
    Rim->SetLightColor(FLinearColor(.46f,.65f,1));
    Rim->SetCastShadows(false);
    Rim->SetVolumetricScatteringIntensity(0);
    Rim->RegisterComponent();
    Ember->SetStaticMesh(Asset(TEXT("Flame")));
    for (USceneComponent* Child : {static_cast<USceneComponent*>(Shaft.Get()),
        static_cast<USceneComponent*>(Ember.Get()),static_cast<USceneComponent*>(TorchLight.Get())})
        Child->AttachToComponent(Kit[10],FAttachmentTransformRules::SnapToTargetIncludingScale);
    TorchLight->SetRelativeLocation(FVector(0,0,43));
    PoseHandle=GetMesh()->RegisterOnBoneTransformsFinalizedDelegate(
        FOnBoneTransformsFinalizedMultiCast::FDelegate::CreateUObject(this,&AHomeworkCharacter::PoseFieldKit));
    PoseFieldKit();
}

void AHomeworkCharacter::PoseFieldKit()
{
    auto Bone=[this](FName Name)
    {
        return GetActorTransform().InverseTransformPosition(GetMesh()->GetSocketLocation(Name));
    };
    auto Segment=[this](int Index,FVector A,FVector B,double Length=30)
    {
        const FVector Axis=B-A;
        const FQuat Rotation=FRotationMatrix::MakeFromZX(Axis.GetSafeNormal(),FVector::ForwardVector).ToQuat();
        Kit[Index]->SetRelativeTransform(FTransform(Rotation,A,FVector(1,1,Axis.Size()/Length)));
    };
    const FVector Pelvis=Bone(TEXT("pelvis")), Neck=Bone(TEXT("neck_01"));
    Segment(0,Pelvis,Neck,48);
    Kit[1]->SetRelativeLocationAndRotation(Neck,FRotator(-4*Stride,0,0));
    for (int Side=0; Side<2; ++Side)
    {
        const int Base=2+Side*6;
        const FVector Hip=Bone(Side ? TEXT("thigh_r"):TEXT("thigh_l"));
        const FVector Knee=Bone(Side ? TEXT("calf_r"):TEXT("calf_l"));
        const FVector Foot=Bone(Side ? TEXT("foot_r"):TEXT("foot_l"));
        const FVector Toe=Bone(Side ? TEXT("ball_r"):TEXT("ball_l"));
        Segment(Base+3,Hip,Knee);
        Segment(Base+4,Knee,Foot);
        FRotator Shoe=(Toe-Foot).Rotation();
        Shoe.Pitch+=27;
        Kit[Base+5]->SetRelativeLocationAndRotation(Foot,Shoe);
        const FVector Shoulder=Bone(Side ? TEXT("upperarm_r"):TEXT("upperarm_l"));
        FVector Elbow=Bone(Side ? TEXT("lowerarm_r"):TEXT("lowerarm_l"));
        FVector Hand=Bone(Side ? TEXT("hand_r"):TEXT("hand_l"));
        FRotator Grip=FRotator::ZeroRotator;
        if (Side)
        {
            // Analytic two-link IK. The pole pulls the elbow down and away from the ribs.
            const double Wave=FMath::Clamp((Foot.Z-Bone(TEXT("foot_l")).Z)/32.,-1.,1.);
            const double Breath=FMath::Sin(GetWorld()->GetTimeSeconds()*2.6);
            const double A=(Elbow-Shoulder).Size(), B=(Hand-Elbow).Size();
            FVector Aim(34+Stride*Wave*4,40,Shoulder.Z-14+Lift*19+Breath*1.1+Wave*Stride*3);
            const FVector Axis=(Aim-Shoulder).GetSafeNormal();
            const double D=FMath::Clamp((Aim-Shoulder).Size(),1.,FMath::Max(1.,A+B-1));
            const double Along=(A*A-B*B+D*D)/(2*D);
            const FVector Pole=FVector::VectorPlaneProject(FVector(-.65,.72,-1),Axis).GetSafeNormal();
            Elbow=Shoulder+Axis*Along+Pole*FMath::Sqrt(FMath::Max(0.,A*A-Along*Along));
            Hand=Shoulder+Axis*D;
            Grip=FRotator(-9+Lift*6+Wave*Stride*5,0,6+Breath);
        }
        Segment(Base,Shoulder,Elbow);
        Segment(Base+1,Elbow,Hand);
        Kit[Base+2]->SetRelativeLocationAndRotation(Hand,Grip);
    }
}

void AHomeworkCharacter::ScheduleSpirit(UBehaviorTree* Tree,UMaterialInterface* Material)
{
    NextTree=Tree;
    NextMaterial=Material;
    ShowPatrolNotice(FText::FromString(TEXT("Spirit banished  /  Next arrival in 5 s")),FLinearColor(.28f,1,.75f));
    GetWorldTimerManager().SetTimer(ReturnTimer,this,&AHomeworkCharacter::ReturnSpirit,5.f);
}

void AHomeworkCharacter::ReturnSpirit()
{
    auto* Nav=UNavigationSystemV1::GetCurrent(GetWorld());
    if (Nav && NextTree && NextMaterial)
    {
        // Prefer a nearby lane beyond sight and outside all sanctuary cutouts.
        TArray<FVector> Lanes={{-1020,0,0},{1020,0,0},{0,1350,0},{-1800,-1250,0},
            {1750,-1400,0},{-2550,1500,0},{2450,1600,0}};
        Lanes.Sort([this](const FVector& A,const FVector& B)
        {
            return FVector::DistSquared2D(A,GetActorLocation())<FVector::DistSquared2D(B,GetActorLocation());
        });
        for (const FVector& Lane:Lanes)
        {
            FNavLocation Spot;
            if (!Nav->ProjectPointToNavigation(Lane,Spot,FVector(240,240,350))
                || FVector::Dist2D(Spot.Location,GetActorLocation())<1150) continue;
            const FTransform Spawn(FRotator(0,(GetActorLocation()-Spot.Location).Rotation().Yaw,0),
                Spot.Location+FVector(0,0,100));
            auto* Spirit=GetWorld()->SpawnActorDeferred<APatrolGuard>(APatrolGuard::StaticClass(),Spawn,
                nullptr,nullptr,ESpawnActorCollisionHandlingMethod::DontSpawnIfColliding);
            if (!Spirit) continue;
            Spirit->bReturned=true;
            Spirit->Behavior=NextTree;
            Spirit->GhostMaterial=NextMaterial;
            Spirit->FinishSpawning(Spawn);
            if (!IsValid(Spirit)) continue;
            ShowPatrolNotice(FText::FromString(TEXT("A new spirit has entered the depot")),FLinearColor(1,.34f,.09f));
            return;
        }
    }
    GetWorldTimerManager().SetTimer(ReturnTimer,this,&AHomeworkCharacter::ReturnSpirit,1.f);
}
