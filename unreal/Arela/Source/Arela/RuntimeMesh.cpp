#include "RuntimeMesh.h"

#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "StaticMeshResources.h"

UStaticMesh *MakeRuntimeMesh(UObject *Outer, const TArray<FRuntimeLod> &Lods,
                             UMaterialInterface *Material) {
    UStaticMesh *Mesh = NewObject<UStaticMesh>(Outer);
    Mesh->GetStaticMaterials().Add(FStaticMaterial(Material, "Default"));
    Mesh->GetStaticMaterials().Last().UVChannelData = FMeshUVChannelInfo(1);
    Mesh->NeverStream = true;

    TUniquePtr<FStaticMeshRenderData> Data = MakeUnique<FStaticMeshRenderData>();
    Data->AllocateLODResources(Lods.Num());
    FBox Box(ForceInit);
    for (int32 L = 0; L < Lods.Num(); ++L) {
        const FRuntimeLod &In = Lods[L];
        FStaticMeshLODResources &Out = Data->LODResources[L];
        const int32 Count = In.Positions.Num();
        Out.VertexBuffers.PositionVertexBuffer.Init(In.Positions);
        Out.VertexBuffers.StaticMeshVertexBuffer.Init(Count, 1);
        for (int32 I = 0; I < Count; ++I) {
            const FVector3f N = In.Normals[I];
            const FVector3f X = FVector3f::CrossProduct(FVector3f(0, 1, 0), N).GetSafeNormal();
            Out.VertexBuffers.StaticMeshVertexBuffer.SetVertexTangents(I, X, N ^ X, N);
            Out.VertexBuffers.StaticMeshVertexBuffer.SetVertexUV(
                I, 0, FVector2f(In.Positions[I].X, In.Positions[I].Y) / 100000.f);
            Box += FVector(In.Positions[I]);
        }
        Out.IndexBuffer.SetIndices(In.Indices, EIndexBufferStride::AutoDetect);
        FStaticMeshSection &Section = Out.Sections.AddDefaulted_GetRef();
        Section.NumTriangles = In.Indices.Num() / 3;
        Section.MaxVertexIndex = Count - 1;
        Section.bCastShadow = true;
        Out.bBuffersInlined = true;
        Data->ScreenSize[L].Default = L == 0 ? 1.f : FMath::Pow(0.5f, float(L));
    }
    Data->Bounds = FBoxSphereBounds(Box);
    Mesh->SetRenderData(MoveTemp(Data));
    Mesh->InitResources();
    Mesh->CalculateExtendedBounds();
    return Mesh;
}
