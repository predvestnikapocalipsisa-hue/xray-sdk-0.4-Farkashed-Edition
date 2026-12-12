#pragma once

class EScene;
class CCustomObject;
class CSceneObject;

namespace ViewportOptimization
{
struct Statistics
{
    u32 candidates = 0, hidden = 0, issued = 0, pending = 0;
    bool stable = false;
    bool available = true;
};
Statistics GetStatistics(EScene* scene);
bool& InstancingEnabled();
bool& OcclusionEnabled();
void Begin(EScene* scene);
void Offer(CCustomObject* object, bool ownerSelected = false, float ownerFade = 1.f);
void Prepare();
void DrawInstances(int priority, bool occludersOnly = false);
// Render trusted static depth before dynamic objects, tools and alpha passes.
void DrawOccluders();
bool SkipGeometry(CSceneObject* object, int priority, bool strict);
void QueryVisibility();
void End();
void Invalidate(EScene* scene);
void InvalidateTransform(EScene* scene, CCustomObject* object);
void Destroy(EScene* scene);
}
