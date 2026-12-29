// Copyright (c) 2026 Evangelion Manuhutu

namespace Ignite;

public interface IInteractable
{
    string InteractionPrompt { get; }
    bool CanInteract(Entity interactor);
    void Interact(Entity interactor);
}
