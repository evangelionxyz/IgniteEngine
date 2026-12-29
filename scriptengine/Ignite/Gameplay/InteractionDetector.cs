// Copyright (c) 2026 Evangelion Manuhutu

using System;

namespace Ignite;

public class InteractionDetector
{
    public float Radius { get; set; } = 2.5f;
    public uint LayerMask { get; set; } = 0xFFFFFFFFu;

    public IInteractable? CurrentTarget { get; private set; }
    public Entity? CurrentEntity { get; private set; }

    public IInteractable? FindClosest(Entity interactor)
    {
        CurrentTarget = null;
        CurrentEntity = null;
        if (interactor == null || interactor.ID == 0)
            return null;

        Mathf.Vector3 origin = interactor.Translation;
        Entity[] candidates = Physics.OverlapSphere(origin, Radius, LayerMask);
        float bestDistSq = float.MaxValue;

        for (int i = 0; i < candidates.Length; i++)
        {
            Entity e = candidates[i];
            if (e.ID == interactor.ID)
                continue;

            var interactable = Ignite.Core.Component.ComponentInternalCalls.GetScriptInstance(e.ID) as IInteractable;
            if (interactable == null || !interactable.CanInteract(interactor))
                continue;

            Mathf.Vector3 d = e.Translation - origin;
            float distSq = d.X * d.X + d.Y * d.Y + d.Z * d.Z;
            if (distSq < bestDistSq)
            {
                bestDistSq = distSq;
                CurrentTarget = interactable;
                CurrentEntity = e;
            }
        }

        return CurrentTarget;
    }

    public bool TryInteract(Entity interactor)
    {
        IInteractable? target = CurrentTarget ?? FindClosest(interactor);
        if (target == null || !target.CanInteract(interactor))
            return false;
        target.Interact(interactor);
        return true;
    }
}
