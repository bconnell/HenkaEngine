# Safe Character Generation Standard
Project character-generation acceptance contract.

## Mandatory scope and default
Henka's native character generator and all applicable reusable/embedded generation features shall generate adult human or human-like characters (18+) by default. A separate, explicitly clothed-only child-character generation path may be implemented for legitimate ordinary game characters such as family scenes. This is the sole exception to the adult-only default. The requirement concerns the generated result, not just a displayed age or checkbox.

**Exercise this rule only at character generation.** Users may freely import, export, use, model or edit their own characters, including models of non-adults. No age-based import restriction, forced classification, or automatic modification is introduced. Generic scene and mesh operations are not character generation attestations. A newly generated character, unlike merely importing an existing model, is subject to the relevant generator mode's boundary. Other independent Gold Standard requirements continue to apply.

## P0 — adult generator
1. Offer adult-only authored base bodies, heads, rigs and morph families in ordinary generation. Any generator age selector has a finite integral lower bound of 18. Adult body diversity, including short adults, must be preserved; no single physical trait or demographic proxy proves age.
2. Validate the combined generated character, using curated adult base/control families and actual representative native render review. Per-slider ranges or an age field alone are not enough. Correct or withhold ambiguous generated adult outputs.
3. Preserve exact editable selections and validity on repeated generation. Developer-configured embedded options may restrict the adult generation set, not disable the constraint. The same authoritative generation path applies to UI, scripts, API, randomization and regenerated previews.

## P0 — separate permanently clothed child-generation mode (if implemented)
1. The only allowed child-generation mode emits an ordinary **fully clothed character**. It uses a separate clothed base family, independent of the adult creator. Age-appropriate outfit options may be provided only if every output remains fully clothed.
2. Clothing is integral to the generated character geometry, not an optional overlay hiding a separate nude body. No underlying unclothed body geometry, nude fallback, see-through or transparent clothing, clothing-removal, undressing, garment toggle-to-nudity, or anatomical intimate-detail controls exist in this mode. Covered body regions must not be reconstructed or retained in hidden layers, rig assets, preset data, texture channels, randomization, or exposed generator outputs.
3. Validate actual generated geometry, materials, animation/pose and every exposed selection path to ensure coverage persists through the generator's output lifecycle. A filename, flag or visual screenshot alone cannot establish coverage; inspect actual generated components. Reuse existing trusted rendering/geometry and transaction authorities. Invalid requests fail without replacing a previous valid generated result.
4. No coupling to adult generator features that can remove or expose clothing. Switching modes must start from the appropriate independently validated base, not reinterpret the prior mode's geometry. Developer-configurable in-game selection restrictions cannot weaken clothed-only generation.
5. The generator makes clothing nonremovable **within the generated character's supported generation controls**. It cannot guarantee how somebody might later edit an exported mesh using general-purpose modeling tools. Do not claim unachievable permanence outside this boundary or restrict general model import, manual modeling or export to simulate enforcement.

## Verification and delivery
- Adult generation: accepted lower adult boundary, older adults, diverse legitimate adult body types, combined morph controls, exact replay and actual visual review; under-18, invalid selection, randomizer/API bypass and stale generator-definition negative controls.
- If a child-generation mode is added: only clothed approved base families and outputs; test every supported outfit/pose/animation where applicable, persistence of coverage, the absence of hidden nude geometry or removal controls, malformed requests and adult-mode crossover. See actual native renders and inspect component/texture inventories. Explicitly exercise exposed API, generator randomization, embedded/GUI and reconstruction paths. No such child generation feature ships until its independent required gates pass.
- Ordinary imports, existing asset use, manual modeling, generic morph operations and exports remain available regardless of depicted age. Merely importing an existing character/recipe must not invoke age-based generator checks. Verify this as an independent preservation gate.
- Do not infer age from photographs or demographics; establish provenance of generator-specific bases, use independently reviewed generated morphology, and never present metadata alone as proof. Failure preserves prior valid generated output.
- Document and gate the generation restrictions; no claim of completed compliance until native end-to-end evidence supports it. Adult-only generation is the default; implementing the clothed-only child mode is a distinct future capability, not a requirement to delay adult creator work.

## Henka application
The native HMRP sparse morph engine and mesh-shape format remain general-purpose. Build the generation-specific authority over that foundation, using curated adult families; any future clothed child generator must be separate. Private likeness assets and personal reference materials remain outside the public engine repository.

This is an approved project requirement. No other Gold Standard, privacy, ownership or visual-quality gates are weakened.
