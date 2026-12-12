#include "DepotPropMeshes.h"

#include "Engine/StaticMesh.h"
#include "MeshDescriptionBuilder.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"

namespace
{
    class FPropMesh
    {
    public:
        FPropMesh()
        {
            FStaticMeshAttributes(Description).Register();
            Builder.SetMeshDescription(&Description);
            for (int32 Index = 0; Index < 3; ++Index)
            {
                Groups.Add(Builder.AppendPolygonGroup(SlotName(Index)));
            }
        }

        void SetSurface(int32 Index) { SurfaceIndex = Index; }

        void Quad(FVector A, FVector B, FVector C, FVector D, FVector Normal, FLinearColor Color)
        {
            if (FVector::DotProduct(FVector::CrossProduct(C - A, B - A), Normal) < 0)
            {
                Swap(B, D);
            }
            const FVector Tangent = (B - A).GetSafeNormal();
            const auto Vertex = [&](FVector Position, FVector2D UV)
            {
                const FVertexInstanceID Id = Builder.AppendInstance(Builder.AppendVertex(Position));
                Builder.SetInstanceTangentSpace(Id, Normal, Tangent, 1.0f);
                Builder.SetInstanceColor(Id, FVector4f(Color.R, Color.G, Color.B, 1.0f));
                Builder.SetInstanceUV(Id, UV);
                return Id;
            };
            const FVertexInstanceID V0 = Vertex(A, FVector2D(0, 0));
            const FVertexInstanceID V1 = Vertex(B, FVector2D(1, 0));
            const FVertexInstanceID V2 = Vertex(C, FVector2D(1, 1));
            const FVertexInstanceID V3 = Vertex(D, FVector2D(0, 1));
            Builder.AppendTriangle(V0, V1, V2, Groups[SurfaceIndex]);
            Builder.AppendTriangle(V0, V2, V3, Groups[SurfaceIndex]);
        }

        void Box(FVector Center, FVector Size, FLinearColor Color, float Yaw = 0)
        {
            const FRotator Rotation(0, Yaw, 0);
            const auto Point = [&](double X, double Y, double Z)
            {
                return Center + Rotation.RotateVector(FVector(X, Y, Z) * Size * 0.5);
            };
            const FVector A = Point(-1, -1, -1);
            const FVector B = Point(1, -1, -1);
            const FVector C = Point(1, 1, -1);
            const FVector D = Point(-1, 1, -1);
            const FVector E = Point(-1, -1, 1);
            const FVector F = Point(1, -1, 1);
            const FVector G = Point(1, 1, 1);
            const FVector H = Point(-1, 1, 1);
            Quad(A, B, C, D, -FVector::UpVector, Color);
            Quad(E, F, G, H, FVector::UpVector, Color);
            Quad(A, B, F, E, -Rotation.RotateVector(FVector::RightVector), Color);
            Quad(D, C, G, H, Rotation.RotateVector(FVector::RightVector), Color);
            Quad(A, D, H, E, -Rotation.Vector(), Color);
            Quad(B, C, G, F, Rotation.Vector(), Color);
        }

        void DrumWall(double Bottom, double Top, double BottomRadius, double TopRadius, FLinearColor Color)
        {
            constexpr int32 Sides = 24;
            for (int32 Side = 0; Side < Sides; ++Side)
            {
                const double AngleA = 2 * UE_PI * Side / Sides;
                const double AngleB = 2 * UE_PI * (Side + 1) / Sides;
                const FVector A(FMath::Cos(AngleA), FMath::Sin(AngleA), 0);
                const FVector B(FMath::Cos(AngleB), FMath::Sin(AngleB), 0);
                const FVector Normal = ((A + B).GetSafeNormal2D()
                    + FVector(0, 0, (BottomRadius - TopRadius) / (Top - Bottom))).GetSafeNormal();

                Quad(A * BottomRadius + FVector(0, 0, Bottom), B * BottomRadius + FVector(0, 0, Bottom),
                    B * TopRadius + FVector(0, 0, Top), A * TopRadius + FVector(0, 0, Top), Normal, Color);
            }
        }

        void DrumCap(double Height, double Radius, FLinearColor Color, bool bTop)
        {
            constexpr int32 Sides = 24;
            const FVector Center(0, 0, Height);
            const FVector Normal = bTop ? FVector::UpVector : -FVector::UpVector;
            for (int32 Side = 0; Side < Sides; ++Side)
            {
                const double AngleA = 2 * UE_PI * Side / Sides;
                const double AngleB = 2 * UE_PI * (Side + 1) / Sides;
                const FVector A = Center + FVector(FMath::Cos(AngleA), FMath::Sin(AngleA), 0) * Radius;
                const FVector B = Center + FVector(FMath::Cos(AngleB), FMath::Sin(AngleB), 0) * Radius;
                Quad(Center, A, (A + B) * 0.5, B, Normal, Color);
            }
        }

        void Build(UStaticMesh& Mesh, TConstArrayView<UMaterialInterface*> Materials, bool bCollidable = true)
        {
            Mesh.GetStaticMaterials().Reset();
            check(Materials.Num() == Groups.Num());
            for (int32 Index = 0; Index < Materials.Num(); ++Index)
            {
                const FName Name = SlotName(Index);
                Mesh.GetStaticMaterials().Emplace(Materials[Index], Name, Name);
            }
            Mesh.bDoFastBuild = false;
            Mesh.CreateBodySetup();
            UBodySetup* Body = Mesh.GetBodySetup();
            Body->RemoveSimpleCollision();
            Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;

            if (bCollidable)
            {
                const FBox Bounds = Builder.ComputeBoundingBox();
                FKBoxElem Shape;
                Shape.Center = Bounds.GetCenter();
                Shape.X = Bounds.GetSize().X;
                Shape.Y = Bounds.GetSize().Y;
                Shape.Z = Bounds.GetSize().Z;
                Body->AggGeom.BoxElems.Add(Shape);
            }
            Body->InvalidatePhysicsData();

            Mesh.SetNumSourceModels(1);
            FMeshBuildSettings& Settings = Mesh.GetSourceModel(0).BuildSettings;
            Settings.bRecomputeNormals = false;
            Settings.bRecomputeTangents = false;
            Settings.bGenerateLightmapUVs = false;
            UStaticMesh::FBuildMeshDescriptionsParams Params;
            Params.bUseHashAsGuid = true;
            verify(Mesh.BuildFromMeshDescriptions({ &Description }, Params));
        }

    private:
        FMeshDescription Description;
        FMeshDescriptionBuilder Builder;
        static FName SlotName(int32 Index)
        {
            return FName(FString::Printf(TEXT("Finish_%d"), Index));
        }

        TArray<FPolygonGroupID> Groups;
        int32 SurfaceIndex = 0;
    };
}

void DepotPropMeshes::BuildCrate(UStaticMesh& Mesh, TConstArrayView<UMaterialInterface*> Materials)
{
    FPropMesh Prop;
    const FLinearColor Oak(0.34f, 0.15f, 0.052f);
    const FLinearColor Frame(0.17f, 0.073f, 0.029f);
    const FLinearColor Steel(0.085f, 0.10f, 0.105f);
    Prop.SetSurface(1);
    Prop.Box(FVector(0, 0, 49), FVector(88, 88, 90), Frame);

    Prop.SetSurface(0);
    const FLinearColor Boards[] = {
        FLinearColor(0.28f, 0.116f, 0.038f), Oak, FLinearColor(0.40f, 0.181f, 0.063f),
        FLinearColor(0.30f, 0.128f, 0.042f), FLinearColor(0.37f, 0.164f, 0.058f)
    };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Boards); ++Index)
    {
        const double Z = 15 + Index * 17;
        const FLinearColor Color = Boards[Index];
        Prop.Box(FVector(0, -45, Z), FVector(89, 3, 16), Color);
        Prop.Box(FVector(0, 45, Z), FVector(89, 3, 16), Color);
        Prop.Box(FVector(-45, 0, Z), FVector(3, 89, 16), Color);
        Prop.Box(FVector(45, 0, Z), FVector(3, 89, 16), Color);
        Prop.Box(FVector(-34 + Index * 17, 0, 94), FVector(16, 88, 4), Color);
    }

    Prop.SetSurface(1);
    for (double Z : { 4.0, 95.0 })
    {
        for (double Sign : { -1.0, 1.0 })
        {
            Prop.Box(FVector(0, Sign * 45, Z), FVector(100, 10, 8), Frame);
            Prop.Box(FVector(Sign * 45, 0, Z), FVector(10, 80, 8), Frame);
        }
    }

    for (double X : { -44.0, 44.0 })
    {
        for (double Y : { -44.0, 44.0 })
        {
            Prop.SetSurface(1);
            Prop.Box(FVector(X, Y, 49), FVector(9, 9, 84), Frame);
            Prop.SetSurface(2);
            Prop.Box(FVector(X, Y, 11), FVector(11, 11, 11), Steel);
            Prop.Box(FVector(X, Y, 87), FVector(11, 11, 11), Steel);
        }
    }
    Prop.Build(Mesh, Materials);
}

void DepotPropMeshes::BuildDrum(UStaticMesh& Mesh, TConstArrayView<UMaterialInterface*> Materials)
{
    FPropMesh Prop;
    const FLinearColor Paint(0.043f, 0.255f, 0.24f);
    const FLinearColor Edge(0.079f, 0.12f, 0.125f);
    const FLinearColor Rib(0.075f, 0.34f, 0.31f);
    const FLinearColor Band(0.72f, 0.31f, 0.048f);

    Prop.SetSurface(1);
    Prop.DrumWall(0, 5, 41, 45, Edge);
    Prop.SetSurface(0);
    Prop.DrumWall(5, 12, 45, 43, Paint);
    Prop.DrumWall(12, 90, 43, 43, Paint);
    Prop.DrumWall(90, 99, 43, 45, Paint);
    Prop.SetSurface(1);
    Prop.DrumWall(99, 104, 45, 45, Edge);
    Prop.DrumWall(101, 104, 39, 39, Edge);
    Prop.DrumCap(0, 41, Edge, false);
    Prop.DrumCap(101, 44.9, Edge, true);
    Prop.SetSurface(0);
    for (double Z : { 24.0, 78.0 })
    {
        Prop.DrumWall(Z - 2, Z, 43, 46, Rib);
        Prop.DrumWall(Z, Z + 4, 46, 46, Rib);
        Prop.DrumWall(Z + 4, Z + 6, 46, 43, Rib);
    }
    Prop.SetSurface(2);
    Prop.DrumWall(49, 55, 43.15, 43.15, Band);
    Prop.Box(FVector(15, 0, 103), FVector(12, 12, 4), Band, 30);
    Prop.Box(FVector(-19, 0, 102.5), FVector(7, 7, 3), Edge, 30);
    Prop.Build(Mesh, Materials);
}

void DepotPropMeshes::BuildWeeds(UStaticMesh& Mesh, TConstArrayView<UMaterialInterface*> Materials)
{
    FPropMesh Prop;
    FRandomStream Seed(8729);
    for (int32 Blade = 0; Blade < 20; ++Blade)
    {
        const double Angle = Seed.FRandRange(0, 2 * UE_PI);
        const FVector Direction(FMath::Cos(Angle), FMath::Sin(Angle), 0);
        const FVector Side(-Direction.Y, Direction.X, 0);
        const FVector Base = Direction * Seed.FRandRange(1.5f, 12.0f);
        const double Height = Seed.FRandRange(13.0f, 31.0f);
        const double Bend = Seed.FRandRange(4.0f, 14.0f);
        const double HalfWidth = Seed.FRandRange(0.60f, 1.50f);
        const FVector Knee = Base + Direction * (Bend * 0.28) + FVector(0, 0, Height * 0.55);
        const FVector Tip = Base + Direction * Bend + FVector(0, 0, Height);
        const FVector Normal = FVector::CrossProduct(Tip - Base, Side).GetSafeNormal();
        Prop.SetSurface(Blade % 3);
        Prop.Quad(Base - Side * HalfWidth, Base + Side * HalfWidth,
            Knee + Side * (HalfWidth * 0.66), Knee - Side * (HalfWidth * 0.66),
            Normal, FLinearColor::White);
        Prop.Quad(Knee - Side * (HalfWidth * 0.66), Knee + Side * (HalfWidth * 0.66),
            Tip + Side * 0.07, Tip - Side * 0.07, Normal, FLinearColor::White);
    }
    Prop.Build(Mesh, Materials, false);
}

namespace
{
    // Elliptical sections in centimetres. The last two values move the centre
    // of a section, allowing tapered fabric, bent fingers and curved hoods.
    struct FSectionRing { double Z, X, Y, DX=0, DY=0; };

    class FCostume : public FPropMesh
    {
    public:
        void Loft(const TCHAR* Hex, std::initializer_list<FSectionRing> Profile, int Sides=16,
                  double Pleat=0, double Fray=0)
        {
            const FLinearColor Paint = FLinearColor::FromSRGBColor(FColor::FromHex(Hex));
            for (auto R = Profile.begin(); R + 1 != Profile.end(); ++R)
            {
                auto Point = [&](const FSectionRing& S, int I)
                {
                    const double A = 2*UE_PI*I/Sides;
                    const double Fold = 1 + Pleat*(FMath::Sin(9*A)+.35*FMath::Cos(15*A));
                    const double Edge = &S==Profile.begin() ? Fray*(.6*FMath::Cos(11*A)+.4*FMath::Sin(17*A)) : 0;
                    return FVector(S.DX+S.X*Fold*FMath::Cos(A),S.DY+S.Y*Fold*FMath::Sin(A),S.Z+Edge);
                };
                for (int I=0; I<Sides; ++I)
                {
                    FVector A=Point(*R,I), B=Point(*R,I+1), C=Point(R[1],I+1), D=Point(R[1],I);
                    FVector N = FVector::CrossProduct(B-A,D-A).GetSafeNormal();
                    if (!N.IsNearlyZero()) Quad(A,B,C,D,N,Paint);
                }
            }
        }

        void Oval(const TCHAR* Hex, FVector P, FVector Size)
        {
            const double X=Size.X, Y=Size.Y, Z=Size.Z;
            Loft(Hex,{{P.Z-Z,.02,.02,P.X,P.Y},{P.Z-Z*.82,.58*X,.58*Y,P.X,P.Y},
                {P.Z-Z*.43,.91*X,.91*Y,P.X,P.Y},{P.Z,X,Y,P.X,P.Y},
                {P.Z+Z*.48,.88*X,.88*Y,P.X,P.Y},{P.Z+Z*.85,.53*X,.53*Y,P.X,P.Y},
                {P.Z+Z,.02,.02,P.X,P.Y}});
        }
        void Patch(const TCHAR* Hex, FVector P, FVector S, float Yaw=0)
        {
            Box(P,S,FLinearColor::FromSRGBColor(FColor::FromHex(Hex)),Yaw);
        }
    };
}

void DepotPropMeshes::BuildCostume(UStaticMesh& Mesh,TConstArrayView<UMaterialInterface*> Materials,int Part)
{
    FCostume M;
    const auto Coat=TEXT("BA5429"), Trim=TEXT("E99B43"), Canvas=TEXT("26494B"), Boot=TEXT("30232A");
    const auto Hair=TEXT("351F1B"), Skin=TEXT("CE845A"), Wool=TEXT("17313B"), Brass=TEXT("EDB961");
    switch (Part)
    {
    case 0: // Waxed field jacket, canvas pack and rolled blanket
        M.Loft(Coat,{{-9,.1,.1},{-8,14,18},{0,15,19},{12,13,16},{33,16,22},{43,14,23},{48,9,13},{49,.1,.1}});
        M.Loft(Boot,{{1,15,19},{6,14.7,18.3}});
        M.Patch(Brass,{14,0,3.5},{3,7,5});
        M.Patch(Wool,{14,0,25},{2,1.3,36});
        for(int S : {-1,1})
        {
            M.Patch(Canvas,{12,S*11.,30},{4,4,30},S*15);
            M.Patch(Brass,{14,S*11.,31},{3,4.4,2});
            M.Patch(Trim,{13,S*7.,17},{3,9,3},S*12);
            M.Patch(Boot,{-16,S*14.,26},{8,4,19});
        }
        M.Loft(Canvas,{{7,.1,.1,-16},{8,7,13,-16},{13,9,15,-16},{36,9,15,-16},{41,7,12,-16},{42,.1,.1,-16}});
        M.Patch(Wool,{-24,0,21},{6,22,17});
        M.Patch(Canvas,{-27,0,26},{3,23,6});
        M.Patch(Brass,{-29,0,24},{1,4,4});
        M.Oval(Trim,{-19,0,39},{7,20,6});
        for(int S : {-1,1})
        {
            M.Oval(Boot,{-19,S*10.,39},{7.4,2.4,6.4});
            M.Patch(Boot,{-25,S*9.,33},{3,3,14});
            M.Patch(Brass,{-27,S*9.,31},{1,3.6,3});
        }
        M.Loft(Wool,{{40,13,16},{46,15,16},{50,13,14},{54,8,9}});
        break;
    case 1: // Face, beard and knitted cap. Origin at base of neck.
        M.Oval(Skin,{0,0,4},{7,7,11});
        M.Oval(Skin,{1,0,15},{10,9,13});
        M.Oval(Hair,{-3,0,17},{10,10,12});
        M.Oval(Hair,{4,0,8},{8,8,6});
        M.Oval(Skin,{11,0,14},{2.5,2,2.6});
        M.Patch(Skin,{11.8,0,10},{1,4,.75});
        for(int S : {-1,1})
        {
            M.Oval(Skin,{0,9.*S,14},{2,1.7,3});
            M.Oval(Hair,{10,3.6*S,16},{1,1,1.3});
            M.Patch(Hair,{10,3.8*S,18},{1,4,1},S*16);
        }
        M.Loft(Canvas,{{18,11,10.6,-1},{24,11.8,11,-1},{29,9,8,-2},{32,5,4,-3},{33,.1,.1,-3}},32,.025);
        M.Loft(Wool,{{18,11.9,11.3,-1},{22,12.2,11.6,-1}},40,.035);
        M.Patch(Brass,{11.3,0,20},{1,5,3});
        break;
    case 2: // Sleeve and elbow pads; animated segments have nominal length 30
        M.Loft(Coat,{{-6,.1,.1},{-3,7,7},{3,9,9},{12,8,8},{25,7,7},{30,7.3,7.3},{35,.1,.1}});
        M.Loft(Trim,{{13,8.2,8.2},{17,8,8}});
        break;
    case 3:
        M.Loft(Coat,{{-4,.1,.1},{0,7.1,7.1},{6,7.6,7.6},{21,6,6},{26,6.3,6.3},{28,.1,.1}});
        M.Loft(Wool,{{24,6.6,6.6},{30,5,5}});
        break;
    case 4:
        M.Oval(Boot,{0,0,0},{5.6,4.7,6.5});
        for(int I=0; I<4; ++I) M.Oval(TEXT("805239"),{2,-2.8,I*2.35-3.5},{4,2.6,1.35});
        M.Oval(Boot,{4,1,3},{2.8,3,2});
        break;
    case 5:
        M.Loft(Wool,{{-7,.1,.1},{0,10,10},{9,10,9.5},{24,8,7.8},{30,7,7},{35,.1,.1}});
        M.Loft(Canvas,{{11,10,10},{17,9.6,9.4}});
        break;
    case 6:
        M.Loft(Canvas,{{-5,.1,.1},{0,7.6,7.6},{9,7.5,7.5},{25,5,5},{30,5,5}});
        M.Loft(Boot,{{17,7.6,7.6},{20,7.6,7.6},{22,6.2,6.2},{32,6,6}});
        break;
    case 7:
        M.Oval(Boot,{6,0,-2},{14,7,7});
        M.Loft(TEXT("16181D"),{{-10,.1,.1,6},{-9,14,7,6},{-6,14.5,7,6},{-5,.1,.1,6}});
        break;
    case 8:
        M.Loft(TEXT("6E351C"),{{-17,.1,.1},{-16,2.2,2.2},{21,2.6,2.6},{28,6,6},{31,.1,.1}});
        for (int I : {-14,14,19}) M.Loft(Brass,{{I*1.,2.9,2.9},{I+2.,2.9,2.9}});
        M.Loft(Boot,{{21,3,3},{26,6,6},{32,7,7},{33,.1,.1}});
        M.Loft(Brass,{{29,7,7},{31,7.4,7.4}});
        break;
    case 9:
        M.Loft(Brass,{{30,.1,.1},{32,6,6},{39,7,6,1},{46,4,3,-1},{51,2,2,-2},{57,.1,.1,2}},20,.12);
        M.Loft(Brass,{{32,2,2,3,3},{40,3,3,4,4},{48,.1,.1,7,5}});
        break;
    case 10: // Shroud, hollow hood, luminous stare and long talons
        M.Loft(TEXT("868EA3"),{{-68,24,32,-13},{-43,21,28,-7},{4,14,18},{37,19,29},
            {57,25,40,3},{64,20,31,5},{70,9,12,8}},80,.115,23);
        M.Loft(TEXT("536281"),{{22,21,34},{50,26,44,3},{62,22,37,5},{73,12,20,8}},64,.085,14);
        M.Loft(TEXT("8198B1"),{{52,23,29,8},{69,24,24,10},{86,21,20,11},
            {98,13,14,8},{105,6,7,3},{110,.1,.1,-6}},48,.05,6);
        M.Oval(TEXT("030307"),{29,0,74},{11,16,21});
        for (int S : {-1,1})
        {
            M.Oval(TEXT("FFFFFF"),{39,6.*S,78},{2,2.7,1.5});
            M.Loft(TEXT("CECEE1"),{{67,.1,.1,39,6.*S},{78,1,1,39,6.*S}});
            M.Loft(TEXT("788296"),{{-15,13,12,25,S*43.},{10,10,10,17,S*43.},{39,13,12,6,S*36.},{56,8,8,3,S*31.}},32,.12,12);
            M.Oval(TEXT("B1BBCE"),{31,S*43.,-9},{7,7,10});
            for(int I=-2; I<=2; ++I)
            {
                double Y=S*(43+2.7*I);
                M.Loft(TEXT("98A6BE"),{{-35+3.*FMath::Abs(I),.1,.1,43,Y+I},{-23,1.5,1.4,35,Y},{-10,2,2,32,Y}},8);
            }
        }
        break;
    }
    M.Build(Mesh,Materials,false);
}
