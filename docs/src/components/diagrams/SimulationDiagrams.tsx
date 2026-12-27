import { DiagramFigure } from "../DiagramFigure";

export function PhysicsSyncDiagram() {
  return (
    <DiagramFigure
      title="Physics 3D & 2D step and ECS transform synchronization"
      minWidth={820}
      caption={
        <>
          Per-frame execution order inside <code>Scene::UpdateRuntime</code>: scripts apply forces/desired velocity,
          <code> Physics2D</code> (Box2D v3) and <code>Physics3D</code> (Jolt) step their worlds, actors write transforms
          back to EnTT (skipping remote network entities and <code>NavAgentComponent</code> actors),
          <code> SyncPostPhysicsTransforms</code> updates children in lockstep, and drained contact events fire C#/Lua callbacks.
        </>
      }
    >
      <svg
        viewBox="0 0 940 370"
        width="940"
        height="370"
        role="img"
        aria-labelledby="phys-sync-title phys-sync-desc"
        className="mx-auto block h-auto w-full"
        style={{ fontFamily: "var(--font-sans)" }}
      >
        <title id="phys-sync-title">Physics simulation and ECS transform sync pipeline</title>
        <desc id="phys-sync-desc">
          Two-row diagram showing C# and Lua script updates feeding Box2D Physics2D and Jolt Physics3D stepping,
          dirty collider/body sync, ECS world-to-local transform writeback, SyncPostPhysicsTransforms hierarchy update,
          collision and activation event draining, vehicles, and ragdoll bone synchronization.
        </desc>
        <defs>
          <marker id="phys-arr" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--ink-muted)" />
          </marker>
          <marker id="phys-arr-a" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Row 1 Section Label */}
        <text x="24" y="28" fill="var(--ink-muted)" fontSize="13" fontWeight="600" letterSpacing="0.03em">
          1. PRE-STEP &amp; DUAL PHYSICS BACKEND STEP
        </text>

        {/* Box 1: Scripts & Transforms */}
        <rect x="24" y="44" width="194" height="82" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="38" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">Scripts &amp; Inputs</text>
        <text x="38" y="92" fill="var(--ink-secondary)" fontSize="12">C# / Lua Update(dt)</text>
        <text x="38" y="112" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">UpdateTransforms()</text>

        {/* Arrow 1 -> 2 */}
        <line x1="218" y1="85" x2="254" y2="85" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#phys-arr)" />

        {/* Box 2: Physics2D (Box2D v3) */}
        <rect x="256" y="44" width="196" height="82" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="270" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">Physics2D (Box2D v3)</text>
        <text x="270" y="92" fill="var(--ink-secondary)" fontSize="12">b2World_Step (12 substeps)</text>
        <text x="270" y="112" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">Rigidbody2D + Shapes</text>

        {/* Arrow 2 -> 3 */}
        <line x1="452" y1="85" x2="488" y2="85" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#phys-arr)" />

        {/* Box 3: Physics3D (Jolt) */}
        <rect x="490" y="44" width="210" height="82" rx="4" fill="var(--accent-soft)" stroke="var(--accent)" strokeWidth="1.3" />
        <text x="504" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">Physics3D (Jolt)</text>
        <text x="504" y="92" fill="var(--ink-secondary)" fontSize="12">20,480 bodies · 32 MB temp</text>
        <text x="504" y="112" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">Simulate(dt) + Joints</text>

        {/* Arrow 3 -> 4 */}
        <line x1="700" y1="85" x2="736" y2="85" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#phys-arr)" />

        {/* Box 4: Dirty Sync & CharCtrl */}
        <rect x="738" y="44" width="178" height="82" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="752" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">Controllers &amp; Sync</text>
        <text x="752" y="92" fill="var(--ink-secondary)" fontSize="12">CharacterController</text>
        <text x="752" y="112" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">dirty flag rebuild</text>

        {/* Vertical transition path down to Row 2 */}
        <path
          d="M 827 126 L 827 166 L 128 166 L 128 194"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.4"
          markerEnd="url(#phys-arr-a)"
        />
        <text x="366" y="159" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          World pos/rot writeback + remote/nav guard
        </text>

        {/* Row 2 Section Label */}
        <text x="24" y="186" fill="var(--ink-muted)" fontSize="13" fontWeight="600" letterSpacing="0.03em">
          2. HIERARCHY LOCKSTEP, EVENTS &amp; SPECIALIZED SOLVERS
        </text>

        {/* Box 5: EnTT Transform Writeback */}
        <rect x="24" y="200" width="208" height="84" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="38" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">EnTT Writeback</text>
        <text x="38" y="248" fill="var(--ink-secondary)" fontSize="12">Parent inv × child world</text>
        <text x="38" y="268" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">TransformComponent</text>

        {/* Arrow 5 -> 6 */}
        <line x1="232" y1="242" x2="268" y2="242" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#phys-arr)" />

        {/* Box 6: Hierarchy Lockstep */}
        <rect x="270" y="200" width="206" height="84" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="284" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">Child Propagation</text>
        <text x="284" y="248" fill="var(--ink-secondary)" fontSize="12">Cameras, rigs, meshes</text>
        <text x="284" y="268" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">SyncPostPhysics...()</text>

        {/* Arrow 6 -> 7 */}
        <line x1="476" y1="242" x2="512" y2="242" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#phys-arr)" />

        {/* Box 7: Event Drain */}
        <rect x="514" y="200" width="198" height="84" rx="4" fill="var(--accent-soft)" stroke="var(--accent)" strokeWidth="1.3" />
        <text x="528" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">Event Queues</text>
        <text x="528" y="248" fill="var(--ink-secondary)" fontSize="12">Enter / Stay / Exit</text>
        <text x="528" y="268" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">DrainCollisionEvents</text>

        {/* Arrow 7 -> 8 */}
        <line x1="712" y1="242" x2="748" y2="242" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#phys-arr)" />

        {/* Box 8: Vehicles & Ragdolls */}
        <rect x="750" y="200" width="166" height="84" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="764" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">Post-Step Rigs</text>
        <text x="764" y="248" fill="var(--ink-secondary)" fontSize="12">Vehicle wheel states</text>
        <text x="764" y="268" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">Ragdoll::SyncToSkel</text>

        {/* Bottom feedback note bar */}
        <rect x="24" y="308" width="892" height="38" rx="4" fill="var(--surface-raised)" stroke="var(--border)" />
        <text x="40" y="332" fill="var(--ink-secondary)" fontSize="12.5">
          Guard rules: remote networked entities &amp; NavAgentComponent actors push ECS transforms → physics (never overwritten); gizmo-dragged bodies skip sync.
        </text>
      </svg>
    </DiagramFigure>
  );
}

export function AnimationPipelineDiagram() {
  return (
    <DiagramFigure
      title="Skeletal animation evaluation, blending, IK & ragdoll pipeline"
      minWidth={820}
      caption={
        <>
          Each <code>AnimatorControllerRuntime</code> evaluates base state-machine motions (<code>SkeletalAnimation</code> clips
          or 2D <code>BlendSpace</code> grids), applies transition cross-fades, override/additive <code>AnimLayer</code> masks,
          and active <code>AnimationMontage</code> notifies, then runs procedural <code>IKSolver</code> passes or blends in
          <code>RagdollInstance</code> simulation before uploading GPU skinning matrices.
        </>
      }
    >
      <svg
        viewBox="0 0 940 370"
        width="940"
        height="370"
        role="img"
        aria-labelledby="anim-pipe-title anim-pipe-desc"
        className="mx-auto block h-auto w-full"
        style={{ fontFamily: "var(--font-sans)" }}
      >
        <title id="anim-pipe-title">Skeletal animation evaluation pipeline</title>
        <desc id="anim-pipe-desc">
          Flow from AnimatorController parameters and state machine transitions through clip and BlendSpace sampling,
          masked layers and montages, Foot and Look-At IK solvers, ragdoll blend, and GPU finalTransforms output.
        </desc>
        <defs>
          <marker id="anim-arr" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--ink-muted)" />
          </marker>
          <marker id="anim-arr-a" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Row 1 */}
        <text x="24" y="28" fill="var(--ink-muted)" fontSize="13" fontWeight="600" letterSpacing="0.03em">
          1. STATE MACHINE &amp; LOCAL POSE SAMPLING
        </text>

        <rect x="24" y="44" width="194" height="82" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="38" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">Animator Params</text>
        <text x="38" y="92" fill="var(--ink-secondary)" fontSize="12">Float · Int · Bool · Str</text>
        <text x="38" y="112" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">AnimTransition rules</text>

        <line x1="218" y1="85" x2="254" y2="85" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#anim-arr)" />

        <rect x="256" y="44" width="204" height="82" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="270" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">Clip / BlendSpace</text>
        <text x="270" y="92" fill="var(--ink-secondary)" fontSize="12">Vec3Key lerp · Quat slerp</text>
        <text x="270" y="112" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">SpringDamper smooth</text>

        <line x1="460" y1="85" x2="496" y2="85" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#anim-arr)" />

        <rect x="498" y="44" width="198" height="82" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="512" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">Layers &amp; Montage</text>
        <text x="512" y="92" fill="var(--ink-secondary)" fontSize="12">Override / Additive</text>
        <text x="512" y="112" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">m_MaskedJoints + notif</text>

        <line x1="696" y1="85" x2="732" y2="85" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#anim-arr)" />

        <rect x="734" y="44" width="182" height="82" rx="4" fill="var(--accent-soft)" stroke="var(--accent)" strokeWidth="1.3" />
        <text x="748" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">Global Pose Build</text>
        <text x="748" y="92" fill="var(--ink-secondary)" fontSize="12">FK parent chain</text>
        <text x="748" y="112" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">rootMotionDelta</text>

        {/* Connector Row 1 -> Row 2 */}
        <path
          d="M 825 126 L 825 166 L 136 166 L 136 196"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.4"
          markerEnd="url(#anim-arr-a)"
        />
        <text x="390" y="159" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          Model-space globalPoses[jointCount]
        </text>

        {/* Row 2 */}
        <text x="24" y="186" fill="var(--ink-muted)" fontSize="13" fontWeight="600" letterSpacing="0.03em">
          2. PROCEDURAL REFINEMENT, RAGDOLL BLEND &amp; SKINNING OUTPUT
        </text>

        <rect x="24" y="200" width="218" height="84" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="38" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">IKSolver Passes</text>
        <text x="38" y="248" fill="var(--ink-secondary)" fontSize="12">Two-Bone · FABRIK · LookAt</text>
        <text x="38" y="268" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">Foot + pelvis raycast</text>

        <line x1="242" y1="242" x2="278" y2="242" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#anim-arr)" />

        <rect x="280" y="200" width="214" height="84" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="294" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">RagdollInstance</text>
        <text x="294" y="248" fill="var(--ink-secondary)" fontSize="12">SwingTwist Jolt bodies</text>
        <text x="294" y="268" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">SyncToSkeleton(w)</text>

        <line x1="494" y1="242" x2="530" y2="242" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#anim-arr)" />

        <rect x="532" y="200" width="194" height="84" rx="4" fill="var(--accent-soft)" stroke="var(--accent)" strokeWidth="1.3" />
        <text x="546" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">Skinning Matrices</text>
        <text x="546" y="248" fill="var(--ink-secondary)" fontSize="12">global × inverseBind</text>
        <text x="546" y="268" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">finalTransforms[]</text>

        <line x1="726" y1="242" x2="762" y2="242" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#anim-arr)" />

        <rect x="764" y="200" width="152" height="84" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="778" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">Sockets &amp; GPU</text>
        <text x="778" y="248" fill="var(--ink-secondary)" fontSize="12">Weapon attachments</text>
        <text x="778" y="268" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">Vertex skin SSBO</text>

        {/* Bottom 2D parallel note */}
        <rect x="24" y="308" width="892" height="38" rx="4" fill="var(--surface-raised)" stroke="var(--border)" />
        <text x="40" y="332" fill="var(--ink-secondary)" fontSize="12.5">
          Parallel 2D path: AnimatorController2D shares the same Animator base (params + transitions) to drive Animation2D sprite UV flipbooks (.anim2d).
        </text>
      </svg>
    </DiagramFigure>
  );
}

export function AudioDspRoutingDiagram() {
  return (
    <DiagramFigure
      title="FMOD audio graph, SoundCue playback & AudioMixer bus routing"
      minWidth={820}
      caption={
        <>
          <code>SoundCue</code> selects a clip using one of five play modes, applies volume/pitch jitter, cooldown, and
          concurrency limits, attaches optional per-voice <code>FmodDsp</code> effects and 3D spatial attributes, and routes
          into the hierarchical <code>AudioMixer</code> channel groups under <code>Master</code> with timed snapshot cross-fades.
        </>
      }
    >
      <svg
        viewBox="0 0 940 360"
        width="940"
        height="360"
        role="img"
        aria-labelledby="aud-dsp-title aud-dsp-desc"
        className="mx-auto block h-auto w-full"
        style={{ fontFamily: "var(--font-sans)" }}
      >
        <title id="aud-dsp-title">Audio DSP and mixer bus routing diagram</title>
        <desc id="aud-dsp-desc">
          Signal flow from SoundCue, FmodSound, and AudioBank sources through per-voice FmodDsp effects and 3D spatializer,
          into SFX, Music, Voice, Ambient, and UI AudioMixer buses, converging into the Master bus and FMOD output.
        </desc>
        <defs>
          <marker id="aud-arr" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--ink-muted)" />
          </marker>
          <marker id="aud-arr-a" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Column Headers */}
        <text x="24" y="28" fill="var(--ink-muted)" fontSize="13" fontWeight="600">SOURCES</text>
        <text x="248" y="28" fill="var(--ink-muted)" fontSize="13" fontWeight="600">VOICE DSP &amp; 3D</text>
        <text x="488" y="28" fill="var(--ink-muted)" fontSize="13" fontWeight="600">MIXER BUSES (ChannelGroup)</text>
        <text x="748" y="28" fill="var(--ink-muted)" fontSize="13" fontWeight="600">OUTPUT</text>

        {/* Column 1: Sources */}
        <rect x="24" y="44" width="184" height="78" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="38" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">SoundCue</text>
        <text x="38" y="92" fill="var(--ink-secondary)" fontSize="12">5 play modes · cooldown</text>
        <text x="38" y="110" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">maxConcurrency = 8</text>

        <rect x="24" y="142" width="184" height="78" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="38" y="168" fill="var(--ink)" fontSize="14" fontWeight="600">FmodSound</text>
        <text x="38" y="190" fill="var(--ink-secondary)" fontSize="12">Sample / Stream · Fade</text>
        <text x="38" y="208" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">min/max 3D distance</text>

        <rect x="24" y="240" width="184" height="78" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="38" y="266" fill="var(--ink)" fontSize="14" fontWeight="600">AudioBank (.fsb)</text>
        <text x="38" y="288" fill="var(--ink-secondary)" fontSize="12">Multi-subsound bank</text>
        <text x="38" y="306" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">PlayBankSubSound()</text>

        {/* Arrows Col 1 -> Col 2 */}
        <line x1="208" y1="83" x2="246" y2="112" stroke="var(--ink-muted)" strokeWidth="1.3" markerEnd="url(#aud-arr)" />
        <line x1="208" y1="181" x2="246" y2="160" stroke="var(--ink-muted)" strokeWidth="1.3" markerEnd="url(#aud-arr)" />
        <line x1="208" y1="279" x2="246" y2="240" stroke="var(--ink-muted)" strokeWidth="1.3" markerEnd="url(#aud-arr)" />

        {/* Column 2: DSP & 3D */}
        <rect x="248" y="64" width="194" height="114" rx="4" fill="var(--accent-soft)" stroke="var(--accent)" strokeWidth="1.3" />
        <text x="262" y="90" fill="var(--ink)" fontSize="14" fontWeight="600">FmodDsp Chain</text>
        <text x="262" y="114" fill="var(--ink-secondary)" fontSize="12">• FmodReverb · Delay</text>
        <text x="262" y="135" fill="var(--ink-secondary)" fontSize="12">• FmodChorus · Distortion</text>
        <text x="262" y="156" fill="var(--ink-secondary)" fontSize="12">• FmodCompressor</text>

        <rect x="248" y="202" width="194" height="96" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="262" y="228" fill="var(--ink)" fontSize="14" fontWeight="600">3D Spatialization</text>
        <text x="262" y="250" fill="var(--ink-secondary)" fontSize="12">Doppler · Rolloff · Pos</text>
        <text x="262" y="272" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">AudioListenerComp</text>

        {/* Arrows Col 2 -> Col 3 */}
        <line x1="442" y1="121" x2="486" y2="121" stroke="var(--ink-muted)" strokeWidth="1.3" markerEnd="url(#aud-arr)" />
        <line x1="442" y1="250" x2="486" y2="215" stroke="var(--ink-muted)" strokeWidth="1.3" markerEnd="url(#aud-arr)" />

        {/* Column 3: Mixer Buses */}
        <rect x="488" y="44" width="214" height="274" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="504" y="69" fill="var(--ink)" fontSize="14" fontWeight="600">AudioMixer Default Buses</text>

        {[
          { y: 84, label: "SFX", detail: "vol / pitch" },
          { y: 128, label: "Music", detail: "vol / pitch" },
          { y: 172, label: "Voice", detail: "vol / pitch" },
          { y: 216, label: "Ambient", detail: "vol / pitch" },
          { y: 260, label: "UI", detail: "vol / pitch" },
        ].map((bus) => (
          <g key={bus.label}>
            <rect x="504" y={bus.y} width="182" height="36" rx="3" fill="var(--surface-raised)" stroke="var(--border)" />
            <text x="516" y={bus.y + 23} fill="var(--ink)" fontFamily="var(--font-mono)" fontSize="12.5" fontWeight="600">
              {bus.label}
            </text>
            <text x="676" y={bus.y + 23} textAnchor="end" fill="var(--ink-muted)" fontSize="12">
              {bus.detail}
            </text>
          </g>
        ))}

        {/* Arrow Col 3 -> Col 4 */}
        <line x1="702" y1="181" x2="746" y2="181" stroke="var(--accent)" strokeWidth="1.6" markerEnd="url(#aud-arr-a)" />

        {/* Column 4: Master + Snapshots */}
        <rect x="748" y="84" width="168" height="92" rx="4" fill="var(--accent-soft)" stroke="var(--accent)" strokeWidth="1.3" />
        <text x="762" y="112" fill="var(--ink)" fontSize="14" fontWeight="600">Master Bus</text>
        <text x="762" y="136" fill="var(--ink-secondary)" fontSize="12">Mute / Master vol</text>
        <text x="762" y="158" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">FMOD::System</text>

        <rect x="748" y="206" width="168" height="82" rx="4" fill="var(--bg)" stroke="var(--border-strong)" strokeDasharray="4 3" />
        <text x="762" y="234" fill="var(--ink)" fontSize="14" fontWeight="600">Snapshots</text>
        <text x="762" y="256" fill="var(--ink-secondary)" fontSize="12">Linear cross-fade</text>
        <text x="762" y="274" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">Update(dt)</text>

        <line x1="832" y1="206" x2="832" y2="178" stroke="var(--ink-muted)" strokeWidth="1.3" strokeDasharray="3 3" markerEnd="url(#aud-arr)" />
      </svg>
    </DiagramFigure>
  );
}

export function AiDecisionNavDiagram() {
  return (
    <DiagramFigure
      title="AI perception, behavior tree decisioning & NavCrowd navigation"
      minWidth={820}
      caption={
        <>
          <code>AIPerception</code> updates vision-cone LOS raycasts and sound alerts into the per-agent
          <code> Blackboard</code>. <code>BehaviorTreeRunner</code> ticks composites, decorators, and leaves to choose
          targets or tactical cover via <code>NavMesh</code> queries, while <code>NavCrowd</code> runs path following,
          local avoidance, stuck detection, and automatic repathing when <code>m_TopologyRevision</code> advances.
        </>
      }
    >
      <svg
        viewBox="0 0 940 360"
        width="940"
        height="360"
        role="img"
        aria-labelledby="ai-nav-title ai-nav-desc"
        className="mx-auto block h-auto w-full"
        style={{ fontFamily: "var(--font-sans)" }}
      >
        <title id="ai-nav-title">AI perception, behavior tree, and navigation flow</title>
        <desc id="ai-nav-desc">
          Closed loop connecting AIPerception senses to Blackboard, BehaviorTreeRunner composites and actions,
          custom grid NavMesh A* and dynamic obstacle carving, NavCrowd steering and avoidance, and back to entity transforms.
        </desc>
        <defs>
          <marker id="ai-arr" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--ink-muted)" />
          </marker>
          <marker id="ai-arr-a" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Row 1 Label */}
        <text x="24" y="28" fill="var(--ink-muted)" fontSize="13" fontWeight="600" letterSpacing="0.03em">
          1. SENSING, MEMORY &amp; DECISION LAYER
        </text>

        <rect x="24" y="44" width="204" height="86" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="38" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">AIPerception</text>
        <text x="38" y="92" fill="var(--ink-secondary)" fontSize="12">Vision cone + Physics LOS</text>
        <text x="38" y="112" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">NotifySound + decay</text>

        <line x1="228" y1="87" x2="264" y2="87" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#ai-arr)" />

        <rect x="266" y="44" width="194" height="86" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="280" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">Blackboard</text>
        <text x="280" y="92" fill="var(--ink-secondary)" fontSize="12">std::variant KV store</text>
        <text x="280" y="112" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">bool · float · vec3 · u64</text>

        <line x1="460" y1="87" x2="496" y2="87" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#ai-arr)" />

        <rect x="498" y="44" width="218" height="86" rx="4" fill="var(--accent-soft)" stroke="var(--accent)" strokeWidth="1.3" />
        <text x="512" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">BehaviorTreeRunner</text>
        <text x="512" y="92" fill="var(--ink-secondary)" fontSize="12">Selector · Sequence · Parallel</text>
        <text x="512" y="112" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">Reactive interrupt reset</text>

        <line x1="716" y1="87" x2="752" y2="87" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#ai-arr)" />

        <rect x="754" y="44" width="162" height="86" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="768" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">Decorators/Leaves</text>
        <text x="768" y="92" fill="var(--ink-secondary)" fontSize="12">Inverter · Cooldown</text>
        <text x="768" y="112" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">Wait · Action · Cond</text>

        {/* Transition down */}
        <path
          d="M 607 130 L 607 166 L 146 166 L 146 196"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.4"
          markerEnd="url(#ai-arr-a)"
        />
        <text x="310" y="159" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          SetAgentTarget() / FindCoverPoint()
        </text>

        {/* Row 2 Label */}
        <text x="24" y="186" fill="var(--ink-muted)" fontSize="13" fontWeight="600" letterSpacing="0.03em">
          2. NAVIGATION GRID, DYNAMIC CARVING &amp; CROWD STEERING
        </text>

        <rect x="24" y="200" width="244" height="86" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="38" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">NavMesh (Custom Grid)</text>
        <text x="38" y="248" fill="var(--ink-secondary)" fontSize="12">A* + LOS string-pulling smooth</text>
        <text x="38" y="268" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">Geometry &amp; TerrainData bake</text>

        <line x1="268" y1="243" x2="304" y2="243" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#ai-arr)" />

        <rect x="306" y="200" width="204" height="86" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="320" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">Dynamic Obstacles</text>
        <text x="320" y="248" fill="var(--ink-secondary)" fontSize="12">AABB / Circle link carve</text>
        <text x="320" y="268" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">m_TopologyRevision++</text>

        <line x1="510" y1="243" x2="546" y2="243" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#ai-arr)" />

        <rect x="548" y="200" width="202" height="86" rx="4" fill="var(--accent-soft)" stroke="var(--accent)" strokeWidth="1.3" />
        <text x="562" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">NavCrowd</text>
        <text x="562" y="248" fill="var(--ink-secondary)" fontSize="12">Avoidance · Yaw facing</text>
        <text x="562" y="268" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">Stuck detect + repath</text>

        <line x1="750" y1="243" x2="786" y2="243" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#ai-arr)" />

        <rect x="788" y="200" width="128" height="86" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="802" y="226" fill="var(--ink)" fontSize="14" fontWeight="600">Agent Pose</text>
        <text x="802" y="248" fill="var(--ink-secondary)" fontSize="12">Transform</text>
        <text x="802" y="268" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">NavAgentComp</text>

        {/* Bottom info strip */}
        <rect x="24" y="308" width="892" height="36" rx="4" fill="var(--surface-raised)" stroke="var(--border)" />
        <text x="40" y="331" fill="var(--ink-secondary)" fontSize="12.5">
          Tactical queries: Raycast2D · FindRandomPointInRadius · FindCoverPoint (with custom cover predicate) · SampleNearestPoint.
        </text>
      </svg>
    </DiagramFigure>
  );
}

export function TerrainRvtStreamingDiagram() {
  return (
    <DiagramFigure
      title="Terrain chunk streaming, WorldPartition, culling & Runtime Virtual Texturing"
      minWidth={820}
      caption={
        <>
          <code>WorldPartition</code> streams nearby <code>WorldCellDescriptor</code> scenes by XZ radius and coordinates
          <code> TerrainTileStreamer</code>. Dirty height/splat edits flow into both <code>TerrainRVTCache</code>
          (virtual page table + albedo/normal atlases) and <code>TerrainRenderer</code> (stitched LOD buffers after
          distance, frustum, horizon, and Hi-Z culling) alongside <code>TerrainFoliageSystem</code> instances.
        </>
      }
    >
      <svg
        viewBox="0 0 940 380"
        width="940"
        height="380"
        role="img"
        aria-labelledby="ter-rvt-title ter-rvt-desc"
        className="mx-auto block h-auto w-full"
        style={{ fontFamily: "var(--font-sans)" }}
      >
        <title id="ter-rvt-title">Terrain streaming, culling, and RVT architecture</title>
        <desc id="ter-rvt-desc">
          Two-tier diagram linking WorldPartition and TerrainData to TerrainTileStreamer LRU atlas, TerrainRVTCache
          physical pages, TerrainCulling visibility stages, TerrainRenderer stitched LOD draw calls, and TerrainFoliageSystem.
        </desc>
        <defs>
          <marker id="ter-arr" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--ink-muted)" />
          </marker>
          <marker id="ter-arr-a" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="6" markerHeight="6" orient="auto-start-reverse">
            <path d="M 0 1.5 L 9 5 L 0 8.5 z" fill="var(--accent)" />
          </marker>
        </defs>

        {/* Row 1 */}
        <text x="24" y="28" fill="var(--ink-muted)" fontSize="13" fontWeight="600" letterSpacing="0.03em">
          1. AUTHORING, PARTITIONING &amp; PAGE STREAMING
        </text>

        <rect x="24" y="44" width="194" height="86" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="38" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">WorldPartition</text>
        <text x="38" y="92" fill="var(--ink-secondary)" fontSize="12">XZ load/unload radii</text>
        <text x="38" y="112" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">1500m / 1800m default</text>

        <line x1="218" y1="87" x2="254" y2="87" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#ter-arr)" />

        <rect x="256" y="44" width="206" height="86" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="270" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">TerrainData Asset</text>
        <text x="270" y="92" fill="var(--ink-secondary)" fontSize="12">Height · Splat0/1 (8L)</text>
        <text x="270" y="112" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">Foliage + Hole R8</text>

        <line x1="462" y1="87" x2="498" y2="87" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#ter-arr)" />

        <rect x="500" y="44" width="200" height="86" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="514" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">TerrainTileStreamer</text>
        <text x="514" y="92" fill="var(--ink-secondary)" fontSize="12">256-page LRU · 2px gut.</text>
        <text x="514" y="112" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">4 uploads / 4 MB cap</text>

        <line x1="700" y1="87" x2="736" y2="87" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#ter-arr)" />

        <rect x="738" y="44" width="178" height="86" rx="4" fill="var(--accent-soft)" stroke="var(--accent)" strokeWidth="1.3" />
        <text x="752" y="70" fill="var(--ink)" fontSize="14" fontWeight="600">TerrainRVTCache</text>
        <text x="752" y="92" fill="var(--ink-secondary)" fontSize="12">8×8×256px (2K atlas)</text>
        <text x="752" y="112" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">Albedo/Rough + N/AO</text>

        {/* Connector down */}
        <path
          d="M 359 130 L 359 166 L 130 166 L 130 198"
          fill="none"
          stroke="var(--ink-muted)"
          strokeWidth="1.4"
          markerEnd="url(#ter-arr)"
        />
        <path
          d="M 827 130 L 827 168 L 598 168 L 598 198"
          fill="none"
          stroke="var(--accent)"
          strokeWidth="1.4"
          strokeDasharray="4 3"
          markerEnd="url(#ter-arr-a)"
        />
        <text x="630" y="161" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">
          Page table + atlas SRVs
        </text>

        {/* Row 2 */}
        <text x="24" y="188" fill="var(--ink-muted)" fontSize="13" fontWeight="600" letterSpacing="0.03em">
          2. VISIBILITY CULLING, STITCHED LOD RENDERING &amp; FOLIAGE
        </text>

        <rect x="24" y="202" width="212" height="88" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="38" y="228" fill="var(--ink)" fontSize="14" fontWeight="600">TerrainCulling</text>
        <text x="38" y="250" fill="var(--ink-secondary)" fontSize="12">Distance · Frustum</text>
        <text x="38" y="270" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">Horizon cone · Hi-Z</text>

        <line x1="236" y1="246" x2="272" y2="246" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#ter-arr)" />

        <rect x="274" y="202" width="218" height="88" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="288" y="228" fill="var(--ink)" fontSize="14" fontWeight="600">LOD Selection</text>
        <text x="288" y="250" fill="var(--ink-secondary)" fontSize="12">5 LODs · RelaxChunkLODs</text>
        <text x="288" y="270" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">EdgeMask stitch IBs</text>

        <line x1="492" y1="246" x2="528" y2="246" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#ter-arr)" />

        <rect x="530" y="202" width="188" height="88" rx="4" fill="var(--accent-soft)" stroke="var(--accent)" strokeWidth="1.3" />
        <text x="544" y="228" fill="var(--ink)" fontSize="14" fontWeight="600">TerrainRenderer</text>
        <text x="544" y="250" fill="var(--ink-secondary)" fontSize="12">Triplanar + height splat</text>
        <text x="544" y="270" fill="var(--accent)" fontFamily="var(--font-mono)" fontSize="12">TerrainMaterial_GPU</text>

        <line x1="718" y1="246" x2="754" y2="246" stroke="var(--ink-muted)" strokeWidth="1.4" markerEnd="url(#ter-arr)" />

        <rect x="756" y="202" width="160" height="88" rx="4" fill="var(--bg)" stroke="var(--border-strong)" />
        <text x="770" y="228" fill="var(--ink)" fontSize="14" fontWeight="600">TerrainFoliage</text>
        <text x="770" y="250" fill="var(--ink-secondary)" fontSize="12">Dense + Sparse inst.</text>
        <text x="770" y="270" fill="var(--ink-muted)" fontFamily="var(--font-mono)" fontSize="12">3 LODs · Wind SSS</text>

        {/* Bottom editor strip */}
        <rect x="24" y="314" width="892" height="40" rx="4" fill="var(--surface-raised)" stroke="var(--border)" />
        <text x="40" y="339" fill="var(--ink-secondary)" fontSize="12.5">
          Editor loop: TerrainEditor stamps dirty rects → TerrainStrokeCommand (per-tile diff undo/redo) → SyncGPU + RVT InvalidateRect().
        </text>
      </svg>
    </DiagramFigure>
  );
}
