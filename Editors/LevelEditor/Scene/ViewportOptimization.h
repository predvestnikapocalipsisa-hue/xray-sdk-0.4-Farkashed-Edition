#pragma once

class EScene;
class CCustomObject;
class CSceneObject;

namespace ViewportOptimization
{
bool& InstancingEnabled();
bool& OcclusionEnabled();
void Begin(EScene* scene);
void Offer(CCustomObject* object, bool ownerSelected = false, float ownerFade = 1.f);
void DrawInstances(int priority);
bool SkipGeometry(CSceneObject* object, int priority, bool strict);
void FinishGeometry();
void End();
void Invalidate(EScene* scene);
void Destroy(EScene* scene);
}
