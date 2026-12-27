import type { DocPageContent } from "../types";
import { CodeBlock } from "../../components/CodeBlock";
import { DataTable } from "../../components/DataTable";
import { Accordion } from "../../components/Accordion";
import {
  PhysicsSyncDiagram,
  AnimationPipelineDiagram,
  AudioDspRoutingDiagram,
  AiDecisionNavDiagram,
  TerrainRvtStreamingDiagram,
} from "../../components/diagrams/SimulationDiagrams";

function SummaryStrip({ items }: { items: { label: string; value: string }[] }) {
  return (
    <dl className="mb-6 grid grid-cols-2 rounded-[4px] border border-[var(--border)] bg-[var(--surface)] sm:grid-cols-4">
      {items.map((item, idx) => (
        <div
          key={item.label}
          className={`px-4 py-3 ${idx % 2 === 0 ? "border-r border-[var(--border)]" : ""} ${
            idx < 2 ? "border-b border-[var(--border)] sm:border-b-0" : ""
          } ${idx === 1 ? "sm:border-r" : ""}`}
        >
          <dt className="text-[12.5px] font-medium text-[var(--ink-muted)]">{item.label}</dt>
          <dd className="m-0 mt-0.5 font-[var(--font-mono)] text-[13.5px] font-semibold text-[var(--ink)]">
            {item.value}
          </dd>
        </div>
      ))}
    </dl>
  );
}

const JOLT_QUERY_CODE = `// ignite/physics/src/ignite/physics/3d/physics_3d.hpp
ignite::physics::Ray ray{ origin, glm::normalize(direction) };
ignite::physics::RaycastHit hit{};

constexpr uint32_t kWorldMask = (1u << 1) | (1u << 3); // Static | Player
if (physics3D->Raycast(ray, hit, 120.0f, kWorldMask))
{
    // hit.point, hit.normal, hit.distance, hit.userData (entity UUID)
}

std::vector<uint64_t> nearby;
physics3D->OverlapSphere(explosionCenter, 6.0f, nearby, kWorldMask);`;

const JOINT_RAGDOLL_CODE = `// Build a Breakable Hinge joint or auto-generate a humanoid ragdoll
ignite::physics::JointDesc hinge;
hinge.type = ignite::physics::JointType::Hinge;
hinge.enableLimits = true;
hinge.limitsMin = -90.0f;
hinge.limitsMax = 90.0f;
hinge.breakForce = 2500.0f;

// RagdollInstance creates dynamic bodies + SwingTwist joints for mapped bones
auto configs = ignite::RagdollInstance::AutoGenerateBoneConfigs(*skeleton, 70.0f);
ragdoll.Build(physics3D, *skeleton, configs, worldMatrix, globalPoses, entityUUID);
ragdoll.AddImpulseAtPosition(hitImpulse, hitWorldPos);`;

const ANIM_CTRL_CODE = `// Runtime parameter updates drive AnimatorController transitions & BlendSpace inputs
runtime.PlayMontage(reloadMontageHandle, 0.12f, 0.18f, 1.0f, false);

controller->SetParamFloat("Speed", horizontalSpeed);
controller->SetParamBool("IsGrounded", character->IsOnGround());
controller->UpdateSkeleton(deltaTime, runtime, assetManager);

// Optional procedural refinement over model-space globalPoses
ignite::IKSolver::ApplyFootAndPelvisIK(
    *skeleton, footCfg, ikState, worldMat, runtime.globalPoses, deltaTime, raycastFn);
ignite::IKSolver::ApplyLookAtIK(
    *skeleton, lookAtCfg, ikState, worldMat, runtime.globalPoses);`;

const SOUND_CUE_CODE = `// Play a 3D spatialized SoundCue routed to the SFX mixer bus
auto &mixer = ignite::AudioMixer::Get();
mixer.InitDefaultBuses(); // Master -> SFX, Music, Voice, Ambient, UI
mixer.TransitionToSnapshot("UnderWater", 0.6f);

FMOD::Channel *ch = footstepCue->Play(
    elapsedSeconds,
    mixer.GetBusChannelGroup("SFX"),
    &worldPos,
    &worldVel);`;

const AI_LOOP_CODE = `// AIPerception writes sight/sound state directly into the agent Blackboard
perception.UpdateSight(pos, forward, playerPos, playerUUID, dt, physics3D, selfUUID, &bb);
perception.NotifySound(pos, gunshotPos, 20.0f, &bb);

// BehaviorTreeRunner ticks reactive selectors, decorators, and leaf actions
btRunner.Tick(dt, selfUUID);

// NavCrowd steers along smoothed A* paths and auto-repaths when obstacles change
uint32_t crateId = navMesh.AddDynamicObstacleAABB(boxMin, boxMax);
crowd.SetAgentTarget(selfUUID, targetPos, &navMesh);
crowd.Update(dt, &navMesh);`;

const TERRAIN_BUILD_CODE = `// Procedural terrain + auto-rule splat baking + RVT invalidation
ignite::TerrainData data;
data.InitFlat(256, 400.0f, 80.0f);
data.InitDefaultLayers();
ignite::TerrainBuilder::GenerateProcedural(data, 0.22f, 1337);
ignite::TerrainBuilder::BakeAutoRulesToSplat(data);

// During editing, strokes record per-tile diffs into TerrainStrokeCommand
terrainEditor.BeginStroke(terrainComp, worldTransform);
terrainEditor.ContinueStroke(terrainComp, worldTransform, dt, /*invert=*/false);
terrainEditor.EndStroke(scene, entityUUID, terrainComp);`;

const PHYSICS_PAGE: DocPageContent = {
  slug: "physics",
  title: "Physics 3D & 2D",
  lead: "Dual physics simulation built in ignite/physics: Jolt Physics for 3D rigid bodies, joints, character controllers, vehicles, and ragdolls; Box2D v3 for 2D bodies and shapes—synchronized cleanly with EnTT transforms every frame.",
  toc: [
    { id: "phys-overview", label: "Architecture overview" },
    { id: "phys-jolt", label: "Jolt Physics 3D setup" },
    { id: "phys-bodies-colliders", label: "Body types, colliders & layers" },
    { id: "phys-joints-ragdolls", label: "Joints & ragdolls" },
    { id: "phys-character-vehicle", label: "Character controller & vehicle" },
    { id: "phys-queries", label: "Spatial queries & events" },
    { id: "phys-box2d", label: "Box2D / Physics2D integration" },
    { id: "phys-ecs-sync", label: "ECS transform synchronization" },
  ],
  body: (
    <>
      <SummaryStrip
        items={[
          { label: "3D backend", value: "Jolt Physics" },
          { label: "2D backend", value: "Box2D v3" },
          { label: "3D body capacity", value: "20,480 bodies" },
          { label: "Collision layers", value: "32 (16 named)" },
        ]}
      />

      <h2 id="phys-overview">Architecture overview</h2>
      <p>
        Physics lives in its own module (<code>ignite/physics/</code>) with zero dependencies on scene or component headers,
        so simulation backends can be instantiated and unit-tested directly against descriptors in{" "}
        <code>physics_types.hpp</code>. The engine wraps both backends behind ECS components in{" "}
        <code>ignite/engine/src/ignite/scene/component.hpp</code> and{" "}
        <code>ignite/engine/src/ignite/physics/2d/physics_2d_component.hpp</code>.
      </p>
      <DataTable
        caption="Core physics source map"
        headers={["Path", "Role", "Key types"]}
        rows={[
          [<code>ignite/physics/src/ignite/physics/physics_types.hpp</code>, "Descriptors & enums", "BodyType, MotionQuality, ColliderType, Physics3DSettings, JointDesc, VehicleDesc"],
          [<code>ignite/physics/src/ignite/physics/3d/physics_3d.hpp</code>, "3D interface", "Physics3D, PhysicsDebugDrawSettings, raycast & overlap queries"],
          [<code>ignite/physics/src/ignite/physics/3d/jolt/jolt_physics.{"{hpp,cpp}"}</code>, "Jolt implementation", "JoltPhysics, JoltContactListener, JoltBodyActivationListener, JoltSameGroupIgnoreFilter"],
          [<code>ignite/physics/src/ignite/physics/3d/physics_collider.hpp</code>, "Collider abstractions", "Box, Sphere, Capsule, Plane, Mesh, HeightField"],
          [<code>ignite/physics/src/ignite/physics/3d/physics_character_controller.hpp</code>, "Character interface", "PhysicsCharacterController"],
          [<code>ignite/physics/src/ignite/physics/3d/physics_vehicle.hpp</code>, "Vehicle interface", "PhysicsVehicle, VehicleInput, VehicleWheelState"],
          [<code>ignite/physics/src/ignite/physics/3d/physics_joint.hpp</code>, "Constraint interface", "PhysicsJoint"],
          [<code>ignite/physics/src/ignite/physics/2d/physics_2d.{"{hpp,cpp}"}</code>, "Box2D v3 wrapper", "Physics2D (b2WorldId, b2BodyId, b2ShapeId)"],
          [<code>ignite/engine/src/ignite/physics/2d/physics_2d_component.hpp</code>, "2D ECS components", "Rigidbody2DComponent, BoxCollider2DComponent, CircleCollider2DComponent"],
        ]}
      />

      <h2 id="phys-jolt">Jolt Physics 3D setup</h2>
      <p>
        <code>Physics3D::Create(Physics3DType::Jolt)</code> instantiates <code>JoltPhysics</code> (note that{" "}
        <code>Physics3DType</code> reserves enum entries for <code>Box3D</code> and <code>PhysX</code>, while Jolt is
        the active 3D backend). On construction, <code>JoltPhysics</code> initializes Jolt&apos;s global factory and
        allocates fixed simulation limits:
      </p>
      <ul>
        <li><strong>Temp allocator:</strong> <code>32 MB</code> (<code>JPH::TempAllocatorImpl</code>) for per-step scratch memory.</li>
        <li><strong>Job system:</strong> <code>JPH::JobSystemThreadPool</code> with <code>2048</code> max physics jobs and <code>hardware_concurrency() - 1</code> worker threads.</li>
        <li><strong>Capacity limits:</strong> <code>20,480</code> bodies, <code>64,000</code> max body pairs, and <code>20,480</code> max contact constraints.</li>
        <li><strong>Broad-phase &amp; filtering:</strong> Two broad-phase layers (<code>BroadPhaseLayers::NON_MOVING</code>, <code>BroadPhaseLayers::MOVING</code>), a 32×32 object-layer collision matrix via <code>JoltObjectLayerPairFilterImpl</code>, and <code>JoltSameGroupIgnoreFilter</code> so bodies sharing a non-zero <code>collisionGroupId</code> (such as articulated rig segments) ignore self-collision.</li>
        <li><strong>Contact &amp; activation tracking:</strong> <code>JoltContactListener</code> maintains a mutex-guarded canonical <code>SubShapePairKey</code> map so <code>OnContactRemoved</code> still emits valid <code>userDataA/B</code> and <code>isTrigger</code> flags on exit events.</li>
      </ul>

      <h2 id="phys-bodies-colliders">Body types, colliders &amp; layers</h2>
      <p>
        Every 3D actor is configured through <code>RigidBodyDesc</code> and backed by either{" "}
        <code>PhysicsStaticActor</code> (<code>JoltStaticPhysicsBody</code>) or <code>PhysicsDynamicActor</code>{" "}
        (<code>JoltDynamicPhysicsBody</code>). Both support discrete and continuous <code>MotionQuality::LinearCast</code>{" "}
        detection, sensor/trigger mode (<code>isSensor</code>), per-axis translation/rotation locks, sleeping, damping,
        gyroscopic force, and velocity caps (default <code>500 m/s</code> linear, <code>~15π rad/s</code> angular).
      </p>
      <DataTable
        caption="3D body types, collider primitives, and default physics layers"
        headers={["Category", "Options / Defaults", "Notes"]}
        rows={[
          ["BodyType", "Static, Kinematic, Dynamic", "Static uses PhysicsStaticActor; Kinematic/Dynamic use PhysicsDynamicActor."],
          ["ColliderType", "Box, Sphere, Capsule, Mesh, Plane, HeightField", "Mesh colliders support convex or triangle meshes; dynamic bodies force convex in Scene."],
          ["HeightFieldColliderDesc", "sampleCount, heights[], holeMask[]", "Matches TerrainData hole masks so actors fall cleanly through carved terrain cutouts."],
          ["PhysicsMaterialDesc", "friction (0.2), restitution (0.0)", "Combine modes: Average, Minimum, Multiply, Maximum; carries surfaceTag string."],
          ["Default layers (0–7)", "Default, Static, Kinematic, Player, Enemy, Trigger, Vehicle, Water", "Up to MAX_PHYSICS_LAYERS (32); CanLayersCollide/SetLayerCollision manage symmetric bitmasks."],
        ]}
      />

      <h2 id="phys-joints-ragdolls">Joints &amp; ragdolls</h2>
      <p>
        <code>PhysicsJoint</code> wraps eight constraint types defined in <code>JointType</code>:{" "}
        <code>Fixed</code>, <code>Distance</code>, <code>Point</code>, <code>Hinge</code>, <code>Slider</code>,{" "}
        <code>Cone</code>, <code>SwingTwist</code>, and <code>SixDOF</code>. Constraints support both local- and
        world-space anchor definitions (<code>JointSpace</code>), automatic connected-anchor computation
        (<code>autoConfigureConnected</code>), angular/linear limits, soft spring frequency &amp; damping, friction,
        velocity/position motors (<code>JointMotorState</code>), and break thresholds (<code>breakForce</code> /{" "}
        <code>breakTorque</code>) checked at the end of every <code>JoltPhysics::Simulate</code> step via{" "}
        <code>CheckBreakCondition</code>.
      </p>
      <p>
        Articulated ragdolls live in <code>ignite/engine/src/ignite/animation/ragdoll_system.hpp</code>{" "}
        (<code>RagdollInstance</code>) and link directly to <code>Physics3D</code>. <code>Build()</code> spawns one
        dynamic box or capsule body per mapped bone connected by <code>SwingTwist</code> joints, while{" "}
        <code>AutoGenerateBoneConfigs()</code> produces default humanoid masses and limits from a <code>Skeleton</code>.
        At runtime it exposes localized impulse helpers (<code>FindNearestJointIndex</code>,{" "}
        <code>AddImpulseAtPosition</code>), settlement tracking (<code>UpdateSettlement</code>,{" "}
        <code>IsSettled</code>), and orientation detection (<code>IsFaceUp</code>) for get-up animations.
      </p>
      <CodeBlock language="cpp" label="joints_and_ragdoll.cpp" code={JOINT_RAGDOLL_CODE} />

      <h2 id="phys-character-vehicle">Character controller &amp; vehicle</h2>
      <p>
        Gameplay actors that need responsive stair-stepping, slope clamping, and moving-platform support use{" "}
        <code>PhysicsCharacterController</code> (<code>JoltCharacterController</code>) configured via{" "}
        <code>CharacterControllerDesc</code>: capsule radius/half-height, <code>maxStepHeight</code> (default{" "}
        <code>0.4 m</code>), <code>maxSlopeAngle</code> (default <code>45°</code>), mass (<code>80 kg</code>),
        friction, gravity factor, and arbitrary <code>up</code> vector. During <code>Scene::UpdateRuntime</code>,
        <code>ccActor-&gt;Move(cc.desiredVelocity, deltaTime)</code> runs each frame and subtracts{" "}
        <code>GetGroundVelocity().y</code> while grounded so characters stick to descending elevators and ramps.
      </p>
      <p>
        Wheeled vehicles use <code>PhysicsVehicle</code> (<code>JoltVehicle</code>) attached to a dynamic chassis body.
        <code>VehicleDesc::DefaultFourWheel()</code> configures front-wheel steering (<code>32°</code>), rear
        handbrake torque (<code>4000 N·m</code>), suspension travel/frequency/damping, engine torque curve
        (<code>500 N·m</code>, <code>1000–6000 RPM</code>), and differential ratio (<code>3.42</code>). Gameplay feeds
        normalized <code>VehicleInput</code> (<code>forward</code>, <code>right</code>, <code>brake</code>,{" "}
        <code>handbrake</code>) and reads per-wheel world transforms, suspension length, steer/spin angles, and{" "}
        <code>isGrounded</code> flags via <code>GetWheelStates()</code>, plus telemetry (<code>GetSpeedKmh</code>,{" "}
        <code>GetEngineRPM</code>, <code>GetCurrentGear</code>).
      </p>

      <h2 id="phys-queries">Spatial queries &amp; events</h2>
      <p>
        <code>Physics3D</code> exposes layer-masked scene queries that return entity UUIDs via <code>userData</code>,
        plus debug line rendering via <code>DrawDebug()</code> controlled by <code>PhysicsDebugDrawSettings</code>
        (shapes, bounding boxes, constraints, velocity vectors, wireframe).
      </p>
      <CodeBlock language="cpp" label="physics_queries.cpp" code={JOLT_QUERY_CODE} />
      <Accordion
        heading="Spatial query & event reference"
        items={[
          {
            id: "phys-query-methods",
            title: "Query methods on Physics3D",
            content: (
              <ul>
                <li><code>Raycast</code> / <code>RaycastAll</code> — single closest hit or sorted multi-hit along a ray up to <code>maxDistance</code>.</li>
                <li><code>SphereCast</code> — swept sphere query for thick projectile, camera-arm, or ground-probe checks.</li>
                <li><code>OverlapSphere</code> / <code>OverlapBox</code> — collects <code>uint64_t</code> <code>userData</code> handles for all overlapping bodies matching <code>layerMask</code>.</li>
              </ul>
            ),
          },
          {
            id: "phys-drain-events",
            title: "Draining contact & activation events",
            content: (
              <p>
                <code>DrainCollisionEvents()</code> swaps out the pending <code>CollisionEvent</code> queue ({" "}
                <code>Enter</code>, <code>Stay</code>, <code>Exit</code>, <code>contactPoint</code>,{" "}
                <code>contactNormal</code>, <code>isTrigger</code>). <code>DrainActivationEvents()</code> drains wake/sleep
                transitions. In <code>Scene::UpdateRuntime</code>, these dispatch to both C# <code>ScriptInstance</code>{" "}
                methods and Lua callbacks (<code>on_collision_*</code> / <code>on_trigger_*</code>).
              </p>
            ),
          },
        ]}
      />

      <h2 id="phys-box2d">Box2D / Physics2D integration</h2>
      <p>
        2D games run on Box2D v3&apos;s opaque handle API (<code>b2WorldId</code>, <code>b2BodyId</code>,{" "}
        <code>b2ShapeId</code>) wrapped by <code>ignite::physics::Physics2D</code>. Each call to{" "}
        <code>Physics2D::Simulate(deltaTime)</code> invokes <code>b2World_Step(m_WorldId, deltaTime, 12)</code> using
        12 substeps for stable stacking and fast-body collisions.
      </p>
      <p>
        ECS entities combine <code>Rigidbody2DComponent</code> with <code>BoxCollider2DComponent</code> or{" "}
        <code>CircleCollider2DComponent</code>. The wrapper provides direct helpers for impulses, forces, torque,
        sleeping, bullet (CCD) flags, gravity scale, damping, and motion locks (<code>SetMotionLock</code>). When a
        component&apos;s <code>dirty</code> flag is set, <code>Scene::UpdateRuntime</code> pushes updated friction,
        density, restitution, and scaled polygon/circle dimensions straight to Box2D before writing simulated XY
        position and Z-axis angle back to <code>TransformComponent</code>.
      </p>

      <h2 id="phys-ecs-sync">ECS transform synchronization</h2>
      <p>
        Notice an important architectural detail in <code>ignite/engine/src/ignite/scene/scene.cpp</code>: both{" "}
        <code>m_Physics2D-&gt;Simulate(deltaTime)</code> and <code>m_Physics3D-&gt;Simulate(deltaTime)</code> currently
        receive the frame <code>deltaTime</code> directly inside <code>Scene::UpdateRuntime</code> (older fixed
        <code>1/60 s</code> calls are commented out). To keep child hierarchies consistent, Ignite runs a dedicated
        world-to-local decomposition pass and calls <code>SyncPostPhysicsTransforms()</code> immediately afterward.
      </p>
      <PhysicsSyncDiagram />
      <ul>
        <li><strong>Parent-child writeback:</strong> When a physics entity has a parent, Ignite multiplies <code>inverse(parentWorld) * childWorld</code>, decomposes into <code>tr.local</code>, and preserves <code>tr.local.scale</code> so physics never corrupts entity scaling.</li>
        <li><strong>Network &amp; navigation ownership:</strong> Remote replicated entities (<code>IsClient()</code> and <code>!isLocalPlayer</code>) and entities with <code>NavAgentComponent</code> push their ECS transform <em>into</em> physics instead of letting physics overwrite gameplay movement.</li>
        <li><strong>Editor safety:</strong> Entities with <code>isGizmoDragging == true</code> are skipped during writeback so viewport manipulation never fights the solver.</li>
      </ul>
    </>
  ),
};

const ANIMATION_AUDIO_PAGE: DocPageContent = {
  slug: "animation-audio",
  title: "Animation & audio",
  lead: "Skeletal and 2D animation pipelines—skeletons, keyframes, state machines, 2D blend spaces, montages, procedural IK, and ragdolls—paired with FMOD Core spatial audio, DSP effect chains, AudioMixer buses, and SoundCue playback.",
  toc: [
    { id: "anim-overview", label: "Animation overview" },
    { id: "anim-skeleton-clips", label: "Skeleton & keyframes" },
    { id: "anim-state-machine", label: "Animator & state machine" },
    { id: "anim-blendspace-montage", label: "BlendSpace, montages & locomotion" },
    { id: "anim-ik-ragdoll", label: "IKSolver & ragdoll blending" },
    { id: "anim-2d", label: "Animation2D flipbooks" },
    { id: "audio-fmod", label: "FMOD integration & sounds" },
    { id: "audio-dsp", label: "FmodDsp effect wrappers" },
    { id: "audio-mixer-cues", label: "AudioMixer buses & SoundCue" },
  ],
  body: (
    <>
      <SummaryStrip
        items={[
          { label: "Animation path", value: "3D Skeletal + 2D" },
          { label: "IK solvers", value: "2-Bone · FABRIK · Look" },
          { label: "Audio backend", value: "FMOD Core" },
          { label: "Default buses", value: "6 (Master + 5)" },
        ]}
      />

      <h2 id="anim-overview">Animation overview</h2>
      <p>
        The animation stack under <code>ignite/engine/src/ignite/animation/</code> shares a common parameter and
        transition base class (<code>Animator</code>) across both 3D skeletal rigs and 2D sprite flipbooks. Each
        instanced entity owns an <code>AnimatorControllerRuntime</code> storing per-instance pose buffers, transition
        cross-fades, layer elapsed timers, active montage state, smoothed BlendSpace inputs, and root-motion deltas.
      </p>
      <AnimationPipelineDiagram />

      <h2 id="anim-skeleton-clips">Skeleton &amp; keyframes</h2>
      <p>
        <code>Skeleton</code> (<code>skeleton.hpp</code>) stores a flat array of <code>Joint</code> entries linked by{" "}
        <code>parentJointId</code> (<code>-1</code> for root), a <code>nameToJointMap</code> lookup, and named{" "}
        <code>JointSocket</code> attachment points (<code>GetSocketWorldTransform</code>) for weapons, VFX, or cameras.
        Each joint carries its <code>defaultTransform</code>, <code>inverseBindPose</code>, and runtime{" "}
        <code>localTransform</code> / <code>globalTransform</code> matrices. <code>GetFinalJointTransforms()</code>
        produces the GPU skinning matrices uploaded for skeletal meshes.
      </p>
      <p>
        <code>SkeletalAnimation</code> (<code>skeletal_animation.hpp</code>) maps joint indices to{" "}
        <code>AnimationChannel</code> tracks containing <code>Vec3Key</code> (translation/scale via linear{" "}
        <code>glm::mix</code>) and <code>QuatKey</code> (rotation via normalized <code>glm::slerp</code>) keyframes
        defined in <code>keyframes.hpp</code>. Clips also store <code>duration</code>, <code>ticksPerSeconds</code>,
        <code>rootMotion</code> / <code>inPlace</code> flags, and normalized <code>AnimationTimelineEvent</code> markers
        for triggering audio assets or script callbacks at exact moments in a clip.
      </p>

      <h2 id="anim-state-machine">Animator &amp; state machine</h2>
      <p>
        <code>Animator</code> (<code>animator/animator.hpp</code>) manages typed parameters (<code>Float</code>,{" "}
        <code>Int</code>, <code>Bool</code>, <code>String</code>) and <code>AnimTransition</code> rules combining
        comparison predicates (<code>Equals</code>, <code>NotEquals</code>, <code>Greater</code>, <code>Less</code>,{" "}
        <code>GreaterEq</code>, <code>LessEq</code>), optional normalized exit times, and cross-fade durations. An empty{" "}
        <code>fromState</code> represents an &ldquo;Any State&rdquo; transition.
      </p>
      <p>
        <code>AnimatorController</code> extends <code>Animator</code> with named <code>AnimState</code> nodes (each
        referencing either a <code>SkeletalAnimation</code> clip or a <code>BlendSpace</code>), plus an ordered stack of{" "}
        <code>AnimLayer</code> tracks supporting <code>Override</code> and <code>Additive</code> blending with optional{" "}
        <code>maskedJoints</code> lists (empty means full-body). Calling <code>UpdateSkeleton(deltaTime, runtime, assetManager)</code>
        advances state timers, fires timeline events, evaluates transitions, and populates{" "}
        <code>runtime.finalTransforms</code>.
      </p>

      <h2 id="anim-blendspace-montage">BlendSpace, montages &amp; locomotion</h2>
      <p>
        <code>BlendSpace</code> (<code>blend_space.hpp</code>) evaluates arbitrary sparse 1D or 2D sample layouts using
        inverse-distance weighting so an exact sample receives weight <code>1.0</code> while intermediate coordinates
        blend smoothly across neighbors. Input smoothing is stored per-instance on <code>AnimatorControllerRuntime</code>{" "}
        and supports six modes via <code>BlendSpaceSmoothingType</code>: <code>Averaged</code>, <code>Linear</code>,{" "}
        <code>Cubic</code>, <code>EaseInOut</code>, <code>Exponential</code>, and <code>SpringDamper</code> (default,
        controlled by <code>dampingRatio</code>).
      </p>
      <ul>
        <li><strong>AnimationMontage:</strong> One-shot or looping overlays (<code>PlayMontage</code> / <code>StopMontage</code>) with blend-in/out times, <code>m_MaskedJoints</code> upper-body masking, range-based <code>AnimNotif</code> windows, and tolerance-triggered <code>AnimNotifyCallback</code> markers for audio or scripts.</li>
        <li><strong>LocomotionController:</strong> Lightweight state container asset (<code>locomotion.hpp</code>) grouping <code>LocomotionState</code> entries that bind either a clip (<code>.ixanim</code>) or a blend space (<code>.bsp</code>) to a target skeleton.</li>
      </ul>
      <CodeBlock language="cpp" label="animator_runtime.cpp" code={ANIM_CTRL_CODE} />

      <h2 id="anim-ik-ragdoll">IKSolver &amp; ragdoll blending</h2>
      <p>
        Procedural adjustments in <code>ik_solver.hpp</code> operate directly on model-space pose arrays after forward
        kinematics:
      </p>
      <DataTable
        caption="Procedural IK solvers in IKSolver"
        headers={["Method", "Algorithm / Behavior", "Key config struct"]}
        rows={[
          [<><code>SolveTwoBoneIK</code> / <code>ApplyTwoBoneIKToPose</code></>, "Analytic two-bone solver with pole-vector hint and maxReachRatio clamp (default 0.999).", "Direct joint indices + weight"],
          [<code>SolveFABRIK</code>, "Multi-bone Forward And Backward Reaching IK preserving exact bone lengths (default 12 iters, 1 mm tol).", "jointPositions[], lockRoot"],
          [<code>ApplyFootAndPelvisIK</code>, "Raycasts left/right feet, damps pelvis Y offset on stairs/ramps, solves both legs.", "FootIKConfig, RuntimeIKState"],
          [<><code>SolveLookAt</code> / <code>ApplyLookAtIK</code></>, "Splits angular delta across spine and head with max-angle clamp and descendant propagation.", "LookAtIKConfig, RuntimeIKState"],
        ]}
      />
      <p>
        After IK, entities with an active <code>RagdollInstance</code> call <code>SyncToSkeleton(..., blendWeight)</code>{" "}
        to blend simulated Jolt bone transforms into <code>globalPoses</code> and recompute skinning matrices—supporting
        smooth hit-reactions, full limp ragdolls, and recovery blends.
      </p>

      <h2 id="anim-2d">Animation2D flipbooks</h2>
      <p>
        2D sprite entities use <code>Animation2D</code> (<code>.anim2d</code> YAML assets storing{" "}
        <code>textureHandle</code>, UV rect <code>Frame</code> lists, <code>fps</code>, and <code>loop</code>) paired
        with <code>AnimatorController2D</code> (<code>animator/animator_controller_2d.hpp</code>). Because{" "}
        <code>AnimatorController2D</code> inherits from the same <code>Animator</code> base class, 2D and 3D state
        machines share identical parameter types, transition operators, and exit-time logic.
      </p>

      <h2 id="audio-fmod">FMOD integration &amp; sounds</h2>
      <p>
        Audio is built on FMOD Core inside <code>ignite/engine/src/ignite/audio/</code>. <code>FmodAudio</code> is an
        engine <code>Subsystem</code> owning the <code>FMOD::System</code>, master <code>FMOD::ChannelGroup</code>,
        registered channel groups, and 3D listener state (position, velocity, forward, up). It exposes Doppler scale,
        distance factor, and rolloff configuration via <code>Set3DSettings()</code> and checks every FMOD call with the{" "}
        <code>FMOD_CHECK</code> macro.
      </p>
      <p>
        <code>FmodSound</code> wraps an <code>FMOD::Sound</code> asset and active <code>FMOD::Channel</code>, supporting
        in-memory samples (<code>Create</code>) or disk streaming (<code>CreateStream</code>), fade-in/out millisecond
        windows, pan/pitch/volume controls, 3D spatial min/max distance attenuation, channel-group assignment, and
        per-voice DSP chains (<code>AddDsp</code> / <code>ClearDsps</code>).
      </p>
      <AudioDspRoutingDiagram />

      <h2 id="audio-dsp">FmodDsp effect wrappers</h2>
      <p>
        <code>ignite/engine/src/ignite/audio/fmod_dsp.hpp</code> wraps common FMOD DSP nodes behind a lightweight{" "}
        <code>FmodDsp</code> base class with <code>SetActive()</code>, <code>IsActive()</code>, and{" "}
        <code>Release()</code> helpers. Attach instances directly to an <code>FmodSound</code> or{" "}
        <code>SoundCue</code>:
      </p>
      <DataTable
        caption="Built-in FmodDsp wrappers"
        headers={["Class", "Exposed controls", "Defaults / ranges"]}
        rows={[
          [<code>FmodDelay</code>, "Basic FMOD delay DSP node", "Standard FMOD defaults"],
          [<code>FmodReverb</code>, "DecayTime, Early/LateDelay, HFRef, Diffusion, Density, LowShelfGain, HighCut, Dry/WetLevel", "Decay 1500 ms [100–2000], Wet -6 dB"],
          [<code>FmodDistortion</code>, "DistortionLevel", "0.5 [0–1]"],
          [<code>FmodChorus</code>, "Mix (%), Rate (Hz), Depth (ms)", "Mix 50%, Rate 0.8 Hz, Depth 3 ms"],
          [<code>FmodCompressor</code>, "Threshold (dB), Ratio, Release (ms), GainMakeup (dB), Sidechain", "Ratio 2.5, Release 100 ms"],
        ]}
      />

      <h2 id="audio-mixer-cues">AudioMixer buses &amp; SoundCue</h2>
      <p>
        <code>AudioMixer</code> (singleton via <code>AudioMixer::Get()</code>) manages hierarchical{" "}
        <code>AudioBusState</code> channel groups initialized with <code>Master</code> at the root and five child buses:{" "}
        <code>SFX</code>, <code>Music</code>, <code>Voice</code>, <code>Ambient</code>, and <code>UI</code>. Each bus
        tracks volume, pitch, <code>duckGain</code>, and mute state.
      </p>
      <ul>
        <li><strong>Snapshots:</strong> <code>AudioMixerSnapshot</code> stores per-bus target volumes and mute states; <code>TransitionToSnapshot(name, blendDurationSeconds)</code> performs a timed linear cross-fade updated in <code>AudioMixer::Update(dt)</code>.</li>
        <li><strong>Sound banks:</strong> <code>AudioBank</code> loads FMOD Core multi-subsound <code>.fsb</code> containers and triggers individual entries directly onto any mixer bus via <code>PlayBankSubSound()</code>.</li>
        <li><strong>SoundCue playback:</strong> <code>SoundCue</code> (<code>sound_cue.hpp</code>) selects entries using five <code>SoundCuePlayMode</code> strategies—<code>Random</code>, <code>Shuffle</code> (bag without repeats), <code>Weighted</code>, <code>Sequence</code>, and <code>SimultaneousMix</code>—while enforcing volume/pitch randomization ranges, <code>cooldownSeconds</code>, <code>maxConcurrency</code> (default <code>8</code>), and 3D spatial distance attenuation. <code>SelectNextEntryIndex(uint32_t *rngState)</code> accepts a caller RNG state for deterministic tests.</li>
      </ul>
      <CodeBlock language="cpp" label="audio_mixer_and_cue.cpp" code={SOUND_CUE_CODE} />
    </>
  ),
};

const AI_TERRAIN_PAGE: DocPageContent = {
  slug: "ai-terrain",
  title: "AI navigation & terrain",
  lead: "Autonomous agent sensing, behavior trees, grid-based A* navigation with dynamic obstacle carving and crowd steering, alongside large-world heightfield terrains, WorldPartition streaming, culling, Runtime Virtual Texturing, foliage instancing, and undoable sculpting.",
  toc: [
    { id: "ai-overview", label: "AI architecture overview" },
    { id: "ai-navmesh", label: "NavMesh generation & queries" },
    { id: "ai-crowd", label: "NavCrowd steering & avoidance" },
    { id: "ai-bt-perception", label: "BehaviorTree & AIPerception" },
    { id: "terrain-overview", label: "TerrainData & authoring" },
    { id: "terrain-streaming", label: "Tile streaming & WorldPartition" },
    { id: "terrain-culling-render", label: "Culling & stitched LOD renderer" },
    { id: "terrain-rvt-material", label: "TerrainRVT & splat materials" },
    { id: "terrain-foliage-editor", label: "Foliage instancing & editor tools" },
  ],
  body: (
    <>
      <SummaryStrip
        items={[
          { label: "Navigation", value: "Custom Grid A* + LOS" },
          { label: "AI decisioning", value: "BT + Blackboard" },
          { label: "Terrain layers", value: "8 splat · 5 LODs" },
          { label: "RVT physical atlas", value: "8×8 × 256px (2K)" },
        ]}
      />

      <h2 id="ai-overview">AI architecture overview</h2>
      <p>
        Ignite&apos;s AI module under <code>ignite/engine/src/ignite/ai/</code> consists of four compact, deterministic
        components with zero third-party navigation dependencies: <code>NavMesh</code>, <code>NavCrowd</code>,{" "}
        <code>BehaviorTreeRunner</code> (with <code>Blackboard</code>), and <code>AIPerception</code>. Each component
        provides custom predicate/RNG overloads so headless unit tests in <code>Ignite.Test</code> can validate pathing,
        perception, and reactive interrupts without launching a full physics or rendering loop.
      </p>
      <AiDecisionNavDiagram />

      <h2 id="ai-navmesh">NavMesh generation &amp; queries</h2>
      <p>
        Rather than integrating Recast/Detour, <code>ignite::NavMesh</code> (<code>ai/nav_mesh.hpp</code>) implements a
        self-contained walkable grid/graph baked either from triangle soup (<code>BuildFromGeometry</code>) or directly
        from a terrain heightfield (<code>BuildFromTerrain</code>). <code>NavBuildSettings</code> configures{" "}
        <code>cellSize</code> (default <code>0.5 m</code>), <code>agentRadius</code> (<code>0.4 m</code>),{" "}
        <code>agentHeight</code> (<code>2.0 m</code>), <code>maxSlopeDegrees</code> (<code>45°</code>),{" "}
        <code>maxStepHeight</code> (<code>0.5 m</code>), physics layer masks, and world bounds.
      </p>
      <ul>
        <li><strong>Pathfinding &amp; smoothing:</strong> <code>FindPath(start, goal, outPath, smoothPath)</code> executes A* across connected <code>NavNode</code> components and optionally applies line-of-sight string-pulling (<code>HasLineOfSight</code>) to eliminate grid zig-zags.</li>
        <li><strong>Tactical queries:</strong> <code>SampleNearestPoint</code>, <code>IsPointWalkable</code>, <code>Raycast2D</code>, <code>FindRandomPointInRadius</code> (accepting optional <code>rngState</code>), and <code>FindCoverPoint</code> (accepting a custom cover predicate).</li>
        <li><strong>Dynamic obstacle carving:</strong> <code>AddDynamicObstacleAABB</code> / <code>AddDynamicObstacleCircle</code> (plus update/remove APIs) toggle local cell block counts and rebuild only affected neighbor links without a full rebake, incrementing <code>m_TopologyRevision</code> so active crowd agents automatically repath.</li>
      </ul>

      <h2 id="ai-crowd">NavCrowd steering &amp; avoidance</h2>
      <p>
        <code>NavCrowd</code> (<code>ai/nav_crowd.hpp</code>) updates all active <code>NavCrowdAgent</code> instances
        each frame against the active <code>NavMesh</code>:
      </p>
      <ul>
        <li><strong>Kinematics &amp; avoidance:</strong> Smooth acceleration up to <code>maxSpeed</code> (default <code>4.0 m/s</code>), <code>stoppingDistance</code> (<code>0.25 m</code>), and weighted agent-to-agent separation via <code>avoidanceWeight</code>.</li>
        <li><strong>Facing modes:</strong> <code>NavFacingMode::FaceVelocity</code> or <code>FaceTarget</code>, turning smoothly toward the target yaw at <code>angularSpeedDeg</code> (default <code>360°/s</code>).</li>
        <li><strong>Stuck detection &amp; auto-repath:</strong> Tracks progress over <code>stuckCheckWindow</code> (<code>1.25 s</code>); if displacement falls below <code>stuckMinProgress</code> (<code>0.25 m</code>) or <code>lastNavRevision</code> lags behind <code>NavMesh::GetTopologyRevision()</code>, the agent automatically triggers a repath and increments <code>repathCount</code>.</li>
      </ul>

      <h2 id="ai-bt-perception">BehaviorTree &amp; AIPerception</h2>
      <p>
        <code>BehaviorTreeRunner</code> executes trees returning <code>{"BTStatus::{Success, Failure, Running}"}</code>{" "}
        against a per-agent <code>Blackboard</code> storing <code>std::variant&lt;bool, int32_t, float, glm::vec3, std::string, uint64_t&gt;</code>.
        It records <code>activeNodeName</code> and <code>lastLeafName</code> for editor inspection.
      </p>
      <DataTable
        caption="Behavior tree node catalog (ai/behavior_tree.hpp)"
        headers={["Category", "Node classes", "Behavior"]}
        rows={[
          ["Composites", "BTSelector, BTReactiveSelector, BTSequence, BTParallel", "Reactive selectors re-evaluate from index 0 and reset interrupted lower-priority children; BTParallel succeeds at successThreshold."],
          ["Decorators", "BTInverter, BTRepeater, BTCooldown", "Invert status, repeat N times (0 = infinite), or gate child execution with a cooldown timer."],
          ["Leaves", "BTWait, BTCondition, BTAction", "Timed wait, boolean predicate, and custom lambda returning Success/Failure/Running."],
        ]}
      />
      <p>
        <code>AIPerception</code> (<code>ai/ai_perception.hpp</code>) drives sight and hearing senses into the{" "}
        <code>Blackboard</code>. <code>UpdateSight()</code> evaluates distance (<code>sightRange = 18 m</code>),
        horizontal cone (<code>sightHalfAngleDeg = 55°</code>), and a physics raycast line-of-sight check (or a
        deterministic <code>LOSCheckFn</code> overload), maintaining <code>alertLevel [0..1]</code> and{" "}
        <code>timeSinceLastSeen</code> decay (<code>alertDecaySeconds = 5 s</code>). <code>NotifySound()</code> checks{" "}
        <code>hearingRange (14 m) + soundRadius</code> and records <code>lastHeardPos</code> with{" "}
        <code>soundDecaySeconds = 6 s</code>.
      </p>
      <CodeBlock language="cpp" label="ai_perception_bt_crowd.cpp" code={AI_LOOP_CODE} />

      <h2 id="terrain-overview">TerrainData &amp; authoring</h2>
      <p>
        Terrain assets live in <code>ignite/engine/src/ignite/terrain/</code>. <code>TerrainData</code> stores a
        heightfield float buffer, two RGBA8 splatmaps (<code>splatMap0</code> for layers 0–3, <code>splatMap1</code>{" "}
        for layers 4–7; <code>kMaxTerrainLayers = 8</code>), an R8 <code>foliageMask</code>, and an R8{" "}
        <code>holeMask</code> (shared with Jolt&apos;s <code>HeightFieldColliderDesc</code>). It tracks fine-grained
        edits via <code>TerrainDirtyRect</code> and per-tile dirty flags so GPU uploads, physics colliders, and RVT
        pages only refresh modified regions.
      </p>
      <p>
        <code>TerrainBuilder</code> provides procedural generation (<code>GenerateProcedural</code>), slope/height/noise
        rule baking (<code>BakeAutoRulesToSplat</code> using <code>TerrainLayerRule</code>), RAW16 import/export, PNG
        splat export, brush evaluation (<code>ApplySculptBrush</code>, <code>ApplyPaintBrush</code>,{" "}
        <code>ApplyFoliageBrush</code>, <code>ApplyHoleBrush</code>), and five built-in <code>BrushPreset</code>{" "}
        profiles: <code>Mountain</code>, <code>Plateau</code>, <code>Canyon</code>, <code>Riverbed</code>, and{" "}
        <code>Eroded</code>.
      </p>

      <h2 id="terrain-streaming">Tile streaming &amp; WorldPartition</h2>
      <p>
        Large worlds combine scene-level cell streaming (<code>ignite/engine/src/ignite/world/world_partition.hpp</code>)
        with tile-level height/splat streaming (<code>terrain_tile_streamer.hpp</code>):
      </p>
      <TerrainRvtStreamingDiagram />
      <ul>
        <li><strong>WorldPartition:</strong> Reads a <code>WorldAsset</code> containing <code>WorldCellDescriptor</code> entries (XZ grid coordinates, payload scene handle, priority, <code>alwaysLoaded</code>). Each update compares XZ distance to <code>loadingRadius</code> (<code>1500 m</code>) and <code>unloadingRadius</code> (<code>1800 m</code>), throttling async work via <code>maxLoadsPerFrame</code> (<code>2</code>) and <code>maxMountsPerFrame</code> (<code>1</code>), and calls <code>SyncTerrainStreaming()</code>.</li>
        <li><strong>TerrainTileStreamer:</strong> Maintains an LRU physical atlas (default <code>maxPhysicalPages = 256</code>, <code>tileSize = 64</code>, <code>gutterSize = 2</code>, <code>streamRadius = 600 m</code>) with frame budgets of <code>4</code> uploads and <code>4 MB</code> per frame. Priority scoring prioritizes tiles closest to both the camera and any active editor brush cursor.</li>
      </ul>

      <h2 id="terrain-culling-render">Culling &amp; stitched LOD renderer</h2>
      <p>
        Before issuing draws, <code>TerrainCulling</code> (<code>terrain_culling.hpp</code>) tests each{" "}
        <code>TerrainChunk</code> through a four-stage visibility pipeline and records counts in{" "}
        <code>TerrainCullingStats</code>:
      </p>
      <ol>
        <li><strong>Distance cull:</strong> Rejects chunks beyond <code>maxVisibleDistance</code>.</li>
        <li><strong>Frustum cull:</strong> AABB test against the active camera <code>Frustum</code>.</li>
        <li><strong>Horizon (normal-cone) cull:</strong> Uses precomputed <code>normalConeAxis</code> and <code>normalConeSinAngle</code> from <code>ComputeChunkMetrics()</code> to drop back-facing ridges.</li>
        <li><strong>CPU Hi-Z occlusion:</strong> Reprojects chunk bounds with <code>prevViewProj</code> and compares against <code>TerrainHiZDepthBufferCPU::SampleMaxRect</code>.</li>
      </ol>
      <p>
        <code>TerrainRenderer</code> supports up to <code>kMaxTerrainLods = 5</code> levels. It picks LODs from
        projected screen-space geometric error (<code>SelectChunkLOD</code>), runs <code>RelaxChunkLODs()</code> so
        neighboring chunks differ by at most one LOD step, computes <code>TerrainEdgeMask</code>{" "}
        (<code>North</code>, <code>South</code>, <code>East</code>, <code>West</code>), and caches stitched index
        buffers (<code>GetOrBuildStitchedLODBuffer</code>) with optional skirts to eliminate cracks and T-junctions.
      </p>

      <h2 id="terrain-rvt-material">TerrainRVT &amp; splat materials</h2>
      <p>
        To avoid sampling up to 24 layer textures (albedo/normal/ORM × 8 layers) for every shaded terrain pixel,{" "}
        <code>TerrainRVTCache</code> (<code>terrain_rvt.hpp</code>) bakes blended material output into two physical
        2048×2048 atlases (default <code>pageSize = 256</code>, <code>pagesPerSide = 8</code>, 64 physical pages backing
        a <code>16×16</code> virtual page grid, throttled to <code>maxPagesBakedPerFrame = 4</code>):
      </p>
      <ul>
        <li><strong>Albedo/Roughness atlas</strong> (<code>GetAlbedoRoughnessAtlas()</code>) and <strong>Normal/AO atlas</strong> (<code>GetNormalAOAtlas()</code>).</li>
        <li><strong>Indirection page table</strong> (<code>GetPageTableTexture()</code>, RGBA8: <code>R=physX</code>, <code>G=physY</code>, <code>B=valid</code>).</li>
        <li><strong>Partial invalidation:</strong> Sculpting or painting calls <code>InvalidateRect(dirtyRect, resolution)</code> so only touched virtual pages re-bake via the LRU queue.</li>
      </ul>
      <p>
        <code>TerrainMaterialUtils::PackTerrainMaterialGPU</code> serializes all 8 <code>TerrainLayer_GPUData</code>{" "}
        entries (tint, UV scale, triplanar threshold, height contrast, slope/height rules, bindless texture indices) plus
        macro fade distance, skirt depth, and RVT texture indices into <code>TerrainMaterial_GPUData</code>. It also
        provides CPU parity helpers (<code>EvaluateLayerWeightsCPU</code>, <code>GetDominantLayerCPU</code>) used for
        footstep audio surfaces and foliage filtering.
      </p>

      <h2 id="terrain-foliage-editor">Foliage instancing &amp; editor tools</h2>
      <p>
        <code>TerrainFoliageSystem</code> (<code>terrain_foliage.hpp</code>) supports both{" "}
        <code>FoliageScatterMode::ProceduralDense</code> (chunk-generated grass/rocks filtered by splat bitmask,
        minimum weight, slope, normalized height, and cluster noise) and <code>SparsePainted</code> (explicit{" "}
        <code>FoliageSparseInstance</code> entries for trees and props). Each <code>FoliageType</code> supports 3 LOD
        mesh handles, wind animation parameters (strength, speed, gust scale), subsurface tint, and terrain-color
        blending packed into <code>FoliageTypeGPU</code> / <code>FoliageInstanceGPU</code> buffers.
      </p>
      <p>
        Interactive editing runs through <code>TerrainEditor</code> (<code>terrain_editor.hpp</code>) with modes{" "}
        <code>Sculpt</code>, <code>Paint</code>, <code>Foliage</code>, and <code>Hole</code>. Before modifying any
        sample during a stroke, <code>CaptureTilesInRadius()</code> snapshots affected tiles into{" "}
        <code>TerrainTileDiff</code> structs; on <code>EndStroke()</code>, it commits a compact{" "}
        <code>TerrainStrokeCommand</code> onto the engine undo/redo stack (including before/after sparse foliage lists).
      </p>
      <CodeBlock language="cpp" label="terrain_build_and_edit.cpp" code={TERRAIN_BUILD_CODE} />
    </>
  ),
};

export const SIMULATION_PAGES: Record<string, DocPageContent> = {
  physics: PHYSICS_PAGE,
  "animation-audio": ANIMATION_AUDIO_PAGE,
  "ai-terrain": AI_TERRAIN_PAGE,
};
