# Reconstruction acceptance packages

These seven packages are executable capability probes for one unchanged engine,
not remakes or a separate game. Gameplay belongs to reusable Lua modules in
`Common`; manifests select data profiles. There are no original player/enemy C
constructors in the test executable.

`PangeaReconstructionTests` assembles each complete package in its output
directory by copying `Common`, the shared `Data/Modules/world` importer, its
manifest, and a representative level/model from the configured external test
asset corpus. Original art is not included in this source tree or the release.
The manifests request bounded 128 MiB script memory and 50 million load/lifecycle
instructions for full original-world decoding. Per-frame limits remain 50,000
instructions, with a one-million aggregate frame budget.
The assembled folder can be opened using `PangeaSandbox --package
<output>/package.json`. Controls are W/D/Space, and Up/Right/Return for player 2.
The pointer probe also accepts a mouse click after its initial quarter second.

CTest runs the actual host, asset decoders, world importer and Lua callbacks.
The driver injects independent SDL gamepad events and a short mouse click; Lua
asserts imported terrain, actor movement, animated joints, attachment transforms,
animation events, player input separation, banked cameras and split views. The
Bugdom 2 profile also drives an attached rider along original spline/path points.
Other data profiles exercise flight/thrust, bug/ball body changes, vehicle
acceleration and original checkpoint crossing, projectile creation and timed
pointer aiming. The Otto profile triangulates up to eight original liquid
polygons and scrolls their material UVs using the generic mesh API.
All seven profiles also decode an original terrain texture into a
source-split mesh patch through Lua and the generic pixel/encoded-image API.
Bugdom exercises its ceiling layer too. Nanosaur reads its original `.trt`
tile-set pixels. These probes do not rebuild complete terrain texture atlases.

This is deliberately not proof that the original games have been reconstructed.
It does not reproduce original controls, enemy AI, vehicle handling, game rules,
weapons, HUDs or visual appearance. The source world decoder preserves placement,
fence, spline, liquid and other records, but these probes only instantiate a few
placement markers, the heightfield, liquid meshes and the path carrier. Full content packages
must interpret those records, author materials and implement the remaining game
logic in Lua. The acceptance suite must grow with those reconstructions rather
than treating these small probes as complete compatibility coverage.
