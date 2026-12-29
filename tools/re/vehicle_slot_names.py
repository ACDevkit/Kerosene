#!/usr/bin/env python3
"""Names, groups and descriptions of the vehicle mod slots, and plain names for the parts the game only numbers.

    python tools/re/vehicle_slot_names.py data/vehicle_parts.txt PARTSLOTS

PARTSLOTS has one "ITEM SLOT" pair of hashes per line: which slot every part goes in, as the running game says it
(native 0xAC7E989CA0303B7A). The S and P lines of vehicle_parts.txt are written again from the tables below; run a second
time it changes nothing. gen_vehicle_data.py makes the file from the game's files; this comes after it.

A slot's first column is the game's own name of it where it is known (its joaat is the slot's hash; "respray_ext_doors"),
else the hash, named from the parts that go in it. Slots in neither table are named from their most common parts, and are
under Advanced.
"""
import collections
import re
import sys

PERF, BODY, WHEELS, PAINT, LIGHTS, INSIDE, POLICE, PLATES, ADV = (
    "Performance", "Body", "Wheels & Tires", "Paint & Wraps", "Lights", "Windows & Interior", "Police & Emergency", "Plates", "Advanced")

# Slots vehicle_parts.txt had no name for.   game's name or hash | group | name | description
NEW = f"""
alarm|{POLICE}|Alarm|The alarm that goes off when someone breaks in.
security_level|{POLICE}|Security Level|How hard the vehicle is to break into and start.
exhaust_audio|{PERF}|Exhaust Sound|How the exhaust sounds.
exhaust_audio_pop|{PERF}|Exhaust Pops|The pops and bangs of the exhaust when you lift off.
wing_l|{BODY}|Front Left Fender|The body panel over the front left wheel.
wing_r|{BODY}|Front Right Fender|The body panel over the front right wheel.
wing_mirrors|{BODY}|Mirrors|The side mirrors.
splitter|{BODY}|Front Splitter|The lip under the front bumper.
skirt_splitter|{BODY}|Side Skirt Splitters|The blades along the bottom of the sides.
diffuser|{BODY}|Rear Diffuser|The fins under the rear bumper.
grill|{BODY}|Grille|The grille at the front.
body_kit|{BODY}|Complete Builds|A whole look in one step: body parts that belong together.
roof_scoops|{BODY}|Roof Scoop|The air scoop on the roof.
roof_attachments|{BODY}|Roof Rack|Racks and bars on the roof.
roof_accessories|{BODY}|Roof Cargo|What is tied to the roof.
bumper_f_canards|{BODY}|Front Canards|The small fins on the corners of the front bumper.
truckbed_extras|{BODY}|Truck Bed Spare Wheels|Spare wheels mounted in the truck bed.
truckbed_accessories|{BODY}|Truck Bed Cage|Cages, racks and bars in the truck bed.
cargo|{BODY}|Cargo Load|What the vehicle carries.
spare_wheels|{BODY}|Spare Wheel|The spare wheel on the outside.
chassis|{BODY}|Frame|The frame the body sits on.
doors_rear|{BODY}|Rear Doors|The rear doors.
47F5FA25|{BODY}|Side Steps|The steps under the doors.
731D1927|{BODY}|Skid Plate|The plate that protects the front from below.
11480FE5|{BODY}|Sump Guard|The plate that protects the engine from below.
2012E970|{BODY}|Wheelie Bars|The bars at the back that keep the vehicle from tipping over.
11E06EAD|{BODY}|Drag Chute|The parachute at the back.
278DD8A3|{BODY}|Fuel Cap|The cap of the fuel tank.
0796D948|{BODY}|Hood Catches|The pins that hold the hood down.
93F5716C|{BODY}|Tow Hook|The hook for towing.
2D2F5CAB|{BODY}|Tow Hook Charm|What hangs from the tow hook.
635872AA|{BODY}|Front Guard|The bars that protect the front.
4E618BCE|{BODY}|Nerf Bars|The bars that protect the sides.
9233BA5E|{BODY}|Aerial Mount|Where the aerial is fixed.
6E5E9918|{BODY}|Roof Extension|What sits on top of the roof, like a taxi's.
18729F39|{BODY}|Rear Box|The box at the back.
983BA8FD|{BODY}|Bike Luggage|Boxes and bags on the back of the bike.
F8B27977|{BODY}|Front Mudguard|The bike's front mudguard.
487B1907|{BODY}|Rear Mudguard|The bike's rear mudguard.
5B2D3E8A|{BODY}|Handguards|The guards in front of the bike's grips.
F28477CE|{BODY}|Handlebars|The bike's handlebars.
0B6BE600|{BODY}|Forks|The bike's front forks.
06DEF7CD|{BODY}|Windshield|The bike's windshield.
7BD41E6F|{BODY}|Sissy Bar|The backrest behind the bike's seat.
54376A3C|{BODY}|Rear Fairing|The cover of the bike's tail.
BE7E6E4D|{PERF}|Boat Motor|The boat's motor.
F9CD9857|{PERF}|Sprocket|The gear wheel that drives the bike's chain.
E07D65E0|{BODY}|Mudflaps|The flaps behind the wheels.
39CB466B|{BODY}|Mudflaps 2|The second pair of flaps behind the wheels.
BA841972|{BODY}|Mudflaps 3|More flaps behind the wheels.
74AD8E42|{BODY}|Mudflaps 4|More flaps behind the wheels.
F77D2A3E|{BODY}|Turret|The turret.
rims|{WHEELS}|Rims|The rim styles of the game.
rims_rear|{WHEELS}|Rear Rims|The rims of the rear wheels.
rims_stickers_spokes|{WHEELS}|Spoke Stickers|Stickers on the spokes of the rims.
12B3C14C|{WHEELS}|Rim Stickers|Stickers around the edge of the rims.
tyres|{WHEELS}|Tire Type|The kind of tire: street, off-road, drift, drag.
tyres_rear|{WHEELS}|Rear Tire Type|The kind of tire on the rear wheels.
tyres_wall_rear|{WHEELS}|Rear Tire Sidewall|The side of the rear tires.
tyres_tread_rear|{WHEELS}|Rear Tire Tread|The pattern of the rear tires.
tyres_tread_sticker|{WHEELS}|Tire Tread Lettering|Lettering on the tires.
calipers_front|{WHEELS}|Front Calipers|The brake calipers in the front wheels.
calipers_rear|{WHEELS}|Rear Calipers|The brake calipers in the rear wheels.
brakediscs_rear|{WHEELS}|Rear Brake Discs|The brake discs in the rear wheels.
respray_wheel_brake_caliper|{WHEELS}|Caliper Color|The color of the brake calipers.
respray_wheel_brake_disc|{WHEELS}|Brake Disc Color|The color of the brake discs.
respray_wheel_valve_cap|{WHEELS}|Valve Cap Color|The color of the caps on the tire valves.
respray_wheel_rim_insert|{WHEELS}|Rim Insert Color|The color of the inlays in the rims.
respray_wheel_rim_lip|{WHEELS}|Rim Lip Color|The color of the outer edge of the rims.
respray_wheel_rim_center|{WHEELS}|Rim Center Color|The color of the middle of the rims.
respray_wheel_lug_nuts|{WHEELS}|Lug Nut Color|The color of the nuts that hold the wheels.
respray_wheel_bolts1|{WHEELS}|Rim Bolt Color|The color of the bolts in the rims.
respray_wheel_bolts2|{WHEELS}|Rim Bolt Color 2|The color of the second set of bolts in the rims.
respray_wheel_rim_side1|{WHEELS}|Rim Side Color|The color of the sides of the spokes.
respray_wheel_rim_side2|{WHEELS}|Rim Side Color 2|The second color of the sides of the spokes.
respray_wheel_rim1_colour|{WHEELS}|Rim Color 1|The main color of the rims.
respray_wheel_rim2_colour|{WHEELS}|Rim Color 2|The second color of the rims.
respray_wheel_rim3_colour|{WHEELS}|Rim Color 3|The third color of the rims.
respray_wheel_rim1_type|{WHEELS}|Rim Finish 1|How the main color of the rims shines.
respray_wheel_rim2_type|{WHEELS}|Rim Finish 2|How the second color of the rims shines.
respray_wheel_rim3_type|{WHEELS}|Rim Finish 3|How the third color of the rims shines.
respray_wheel_rim1_specular|{ADV}|Rim Sheen 1|The color the main rim finish shines in.
respray_wheel_rim2_specular|{ADV}|Rim Sheen 2|The color the second rim finish shines in.
respray_wheel_rim3_specular|{ADV}|Rim Sheen 3|The color the third rim finish shines in.
lights_rims_rear|{LIGHTS}|Rear Rim Lights|The lights in the rear rims.
indicator_tint_front|{LIGHTS}|Front Indicator Tint|The color of the glass over the front indicators.
indicator_tint_rear|{LIGHTS}|Rear Indicator Tint|The color of the glass over the rear indicators.
DBA01671|{LIGHTS}|Headlight Bulbs|Halogen or LED, and how warm their light is.
window_tints|{INSIDE}|Window Tint|How dark the windows are, and their color.
manufacturer_interior_layout|{INSIDE}|Factory Interior Layout|The colors the maker gives the interior.
propset_interior_seat|{INSIDE}|Things on the Seats|What lies on the seats.
interior_shifter_head|{INSIDE}|Shifter Knob|The knob of the gear lever: dice, a piston, a knife's grip.
interior_rollcage|{INSIDE}|Roll Cage|The safety cage inside.
seat_lf|{INSIDE}|Driver's Seat|The seat on the left.
seat_rf|{INSIDE}|Passenger's Seat|The seat on the right.
1ACE9851|{INSIDE}|Seat Style|The shape of the seats.
B93C5532|{INSIDE}|Rear Seat Style|The shape of the other seats.
D628C6AD|{INSIDE}|Cabin Storage|Shelves, cabinets and partitions behind the seats.
A00E9BB6|{INSIDE}|Interior Color 1|The main color of the interior.
32A87BF6|{INSIDE}|Interior Color 2|The second color of the interior.
7EB78BC5|{INSIDE}|Interior Color 3|The third color of the interior.
3FF7D4B1|{INSIDE}|Interior Color 4|The fourth color of the interior.
4B9516FD|{INSIDE}|Interior Material 1|What the main part of the interior is made of.
5C667635|{INSIDE}|Interior Material 2|What the second part of the interior is made of.
FAD87EE4|{INSIDE}|Interior Material 3|What the third part of the interior is made of.
6D856DCA|{INSIDE}|Interior Material 4|What the fourth part of the interior is made of.
07E6C5F6|{INSIDE}|Upholstery|Leather, velvet, suede or animal print.
respray_int_roof_lining|{INSIDE}|Roof Lining Color|The color of the ceiling inside.
respray_int_stitching|{INSIDE}|Stitching Color|The color of the seams.
respray_int_piping|{INSIDE}|Seat Piping Color|The color of the edges of the seats.
respray_int_pedals|{INSIDE}|Pedal Color|The color of the pedals.
respray_int_seat_center|{INSIDE}|Seat Center Color|The color of the middle of the seats.
respray_int_seat_inner|{INSIDE}|Seat Inner Color|The color of the inner sides of the seats.
respray_int_seat_back|{INSIDE}|Seat Back Color|The color of the backs of the seats.
respray_int_mod_seat|{INSIDE}|Custom Seat Color|The color of seats fitted later.
respray_int_mod_seat_center|{INSIDE}|Custom Seat Center Color|The color of the middle of seats fitted later.
respray_int_door_upper|{INSIDE}|Inner Door Color (Top)|The color of the top of the doors, inside.
respray_int_door_middle|{INSIDE}|Inner Door Color (Middle)|The color of the middle of the doors, inside.
respray_int_door_lower|{INSIDE}|Inner Door Color (Bottom)|The color of the bottom of the doors, inside.
respray_int_dashboard|{INSIDE}|Dashboard Color|The color of the top of the dashboard.
respray_int_dash_lower|{INSIDE}|Lower Dashboard Color|The color of the bottom of the dashboard.
respray_int_steering|{INSIDE}|Steering Wheel Color|The color of the steering wheel.
respray_int_steering_center|{INSIDE}|Steering Wheel Center Color|The color of the middle of the steering wheel.
respray_int_steering_detail|{INSIDE}|Steering Wheel Trim Color|The color of the trim on the steering wheel.
respray_int_steering_marker|{INSIDE}|Steering Wheel Marker Color|The color of the mark at the top of the steering wheel.
respray_int_tunnel|{INSIDE}|Center Console Color|The color of the console between the seats.
respray_int_rollcage|{INSIDE}|Roll Cage Color|The color of the safety cage.
respray_int_shifter_top|{INSIDE}|Shifter Knob Color|The color of the gear lever's knob.
respray_int_shifter_gaiter|{INSIDE}|Shifter Boot Color|The color of the cover around the gear lever.
respray_int_speakers|{INSIDE}|Speaker Color|The color of the speakers.
respray_int_carpet|{INSIDE}|Carpet Color|The color of the carpet.
respray_ext_roof|{PAINT}|Roof Color|The color of the roof alone.
respray_ext_bonnet|{PAINT}|Hood Color|The color of the hood alone.
respray_ext_boot|{PAINT}|Trunk Color|The color of the trunk alone.
respray_ext_doors|{PAINT}|Door Color|The color of the doors alone.
respray_ext_wings|{PAINT}|Fender Color|The color of the fenders alone.
respray_ext_skirts|{PAINT}|Side Skirt Color|The color of the side skirts alone.
respray_ext_skirt_detail|{PAINT}|Side Skirt Trim Color|The color of the trim on the side skirts.
respray_ext_skirt_splitter|{PAINT}|Side Skirt Splitter Color|The color of the blades under the side skirts.
respray_ext_bumper_r|{PAINT}|Rear Bumper Color|The color of the rear bumper alone.
respray_ext_bumper_f_detail|{PAINT}|Front Bumper Trim Color|The color of the trim on the front bumper.
respray_ext_bumper_r_detail|{PAINT}|Rear Bumper Trim Color|The color of the trim on the rear bumper.
respray_ext_bumper_canards|{PAINT}|Canard Color|The color of the small fins on the bumper.
respray_ext_splitter_f|{PAINT}|Front Splitter Color|The color of the lip under the front bumper.
respray_ext_splitter_r|{PAINT}|Rear Splitter Color|The color of the lip under the rear bumper.
respray_ext_diffuser|{PAINT}|Diffuser Color|The color of the fins under the rear bumper.
respray_ext_grill|{PAINT}|Grille Color|The color of the grille.
respray_ext_grill_detail|{PAINT}|Grille Trim Color|The color of the trim on the grille.
respray_ext_badge|{PAINT}|Badge Color|The color of the maker's badge.
respray_ext_bullbars|{PAINT}|Bull Bar Color|The color of the bull bar.
respray_ext_spoiler_body|{PAINT}|Spoiler Color|The color of the spoiler.
respray_ext_spoiler_arms|{PAINT}|Spoiler Arm Color|The color of the arms that hold the spoiler.
respray_ext_spoiler_tips|{PAINT}|Spoiler End Color|The color of the ends of the spoiler.
respray_ext_lip_spoiler|{PAINT}|Lip Spoiler Color|The color of the small spoiler on the trunk's edge.
respray_ext_mirror_detail|{PAINT}|Mirror Trim Color|The color of the trim on the mirrors.
respray_ext_door_handle|{PAINT}|Door Handle Color|The color of the door handles.
respray_ext_roof_scoop|{PAINT}|Roof Scoop Color|The color of the air scoop on the roof.
respray_ext_roof_attachments|{PAINT}|Roof Rack Color|The color of the racks and bars on the roof.
respray_ext_roof_accessory|{PAINT}|Roof Cargo Color|The color of what is on the roof.
respray_ext_roof_accessory_base|{PAINT}|Roof Cargo Base Color|The color of what holds things on the roof.
respray_ext_arch_covers|{PAINT}|Wheel Arch Color|The color of the covers around the wheels.
respray_ext_tow_strap|{PAINT}|Tow Strap Color|The color of the tow strap.
respray_ext_tow_hook|{PAINT}|Tow Hook Color|The color of the tow hook.
respray_ext_bonnet_catches|{PAINT}|Hood Catch Color|The color of the pins that hold the hood.
respray_ext_wipers|{PAINT}|Wiper Color|The color of the wipers.
respray_ext_trim1|{PAINT}|Body Trim Color 1|The color of the strips along the body.
respray_ext_trim2|{PAINT}|Body Trim Color 2|The second color of the strips along the body.
1966440B|{PAINT}|Soft Top Color|The color of the cloth roof.
respray_eng_block|{PAINT}|Engine Block Color|The color of the engine block.
respray_eng_cover|{PAINT}|Engine Cover Color|The color of the cover on the engine.
respray_eng_belt|{PAINT}|Engine Belt Color|The color of the belts of the engine.
respray_eng_hoses_1|{PAINT}|Engine Hose Color 1|The color of the hoses of the engine.
respray_eng_hoses_2|{PAINT}|Engine Hose Color 2|The second color of the hoses of the engine.
respray_eng_cables|{PAINT}|Engine Cable Color|The color of the cables of the engine.
respray_eng_fan|{PAINT}|Engine Fan Color|The color of the cooling fan.
respray_eng_cap|{PAINT}|Engine Cap Color|The color of the caps in the engine bay.
respray_eng_snorkel_head|{PAINT}|Snorkel Head Color|The color of the top of the snorkel.
livery_bumper_f|{PAINT}|Front Bumper Livery|The design on the front bumper.
livery_bumper_r|{PAINT}|Rear Bumper Livery|The design on the rear bumper.
livery_roof|{PAINT}|Roof Livery|The design on the roof.
stickers_bumper_rear|{PAINT}|Rear Bumper Stickers|Stickers on the rear bumper.
stickers_body_main|{PAINT}|Body Stickers|Stickers on the body.
428C78D4|{PAINT}|Truck Back Graffiti|Graffiti on the back of the truck.
plate_front|{PLATES}|Front Plate|The plate at the front.
plate_front_rear|{PLATES}|Plate Design|The design of both plates: the states and special ones.
plate_base|{PLATES}|Plate Frame|The frame around the plate.
EFB569F5|{PLATES}|Plate Position|Where the bike's plate is.
3B15E7E2|{POLICE}|Roof Siren Bar|The bar with the sirens on the roof.
3932473B|{POLICE}|Plate Reader|The police camera that reads plates.
2E3ACCE1|{INSIDE}|Interior Fabric|What the seats and trim are covered with.
41842DC9|{INSIDE}|Center Console|The console between the seats.
D3EB6F9D|{INSIDE}|Rear Seats|The seats in the back.
AE729CC4|{BODY}|Aero Cover Kit|Covers that help the air go around the vehicle, in one step.
050257B2|{BODY}|Truck Nuts|What hangs under the rear bumper.
DAF5042E|{BODY}|Work Equipment|Buckets, shields and other tools of the vehicle's work.
7029E21B|{BODY}|Taxi Rear Bumper Guard|The guard on a taxi's rear bumper.
2C78798F|{BODY}|Front Fairing|The cover at the front of the bike.
00137DC6|{BODY}|Door Style|The shape of the doors.
C62A212A|{BODY}|Off-Road Wheel Arches|Wider covers around the wheels.
BE7EF588|{BODY}|Racing Roof Spoiler|The spoiler at the back of the roof.
C56221AC|{BODY}|Racing Trunk Spoiler|The spoiler on the trunk.
8D0CF489|{BODY}|Whale Tail Intake|The air intake in the whale tail spoiler.
C057654A|{BODY}|Left Weapon|The weapon on the left side.
AE14C0C5|{BODY}|Right Weapon|The weapon on the right side.
7570E9F7|{BODY}|Mast|The mast of the boat.
31168094|{BODY}|Sign Mesh|What the sign is mounted on.
E8EA14FC|{BODY}|Truck Bed Type|Which bed the truck has.
6C83DBDB|{BODY}|Truck Bed Type 2|Which bed the truck has, on some models.
F301BB67|{BODY}|Cargo Set|What the vehicle carries, in one step.
794FFFD3|{WHEELS}|Front Wheel Aero Cover|The smooth cover over the bike's front wheel.
9E5F49F1|{WHEELS}|Rear Wheel Aero Cover|The smooth cover over the bike's rear wheel.
BB36E0EE|{WHEELS}|Wheel Set|Wheels, tires and sizes in one step.
F898A14E|{WHEELS}|Center Caps 2|More caps for the middle of the rims.
FD903EB7|{WHEELS}|Tire Set 1|Tires with their sidewall and tread in one step.
142F3ECC|{WHEELS}|Tire Set 2|Tires with their sidewall and tread in one step.
9FF02482|{WHEELS}|Tire Set 3|Tires with their sidewall and tread in one step.
15CEB2AA|{LIGHTS}|Neon Color 1|The color of the first neon lights.
52B492A1|{LIGHTS}|Neon Color 2|The color of the second neon lights.
D0A6F538|{LIGHTS}|Neon Color 3|The color of the third neon lights.
E709E2D2|{LIGHTS}|Matching Neon|Neon lights in the color of the vehicle.
A90BDA68|{LIGHTS}|Bed Lights 2|More lights in the truck bed.
075AE741|{LIGHTS}|Body Reflectors|The reflectors on the body.
5405652C|{LIGHTS}|Rear Bumper Reflectors|The reflectors on the rear bumper.
14BE37BC|{PAINT}|Crew Tags 2|The tags of a crew or a sponsor.
06601B00|{PAINT}|Crew Tags 3|The tags of a crew or a sponsor.
830F093E|{PAINT}|Crew Tags 4|The tags of a crew or a sponsor.
8DEEC911|{PAINT}|Truck Back Stickers 2|More stickers on the back of the truck.
AC70878E|{POLICE}|Rear Emergency Equipment|What an ambulance or a fire truck has at the back.
3DAFD9EE|{POLICE}|Police Equipment 1|What the police fit to the vehicle.
8A28644C|{POLICE}|Police Equipment 2|What the police fit to the vehicle.
2FBB0D9A|{POLICE}|Extra Security 1|More protection against thieves.
A352D2D2|{POLICE}|Extra Security 2|More protection against thieves.
F1EA1F74|{POLICE}|Sirens 2|More sirens.
1B69FD33|{POLICE}|Sirens 3|More sirens.
paint1_type|{ADV}|Primary Finish|How the primary color shines. The Colors page sets it for you.
paint2_type|{ADV}|Secondary Finish|How the secondary color shines. The Colors page sets it for you.
paint3_type|{ADV}|Third Finish|How the third color shines. The Colors page sets it for you.
paint4_type|{ADV}|Fourth Finish|How the fourth color of the paint shines.
paint1_specular|{ADV}|Primary Sheen|The color the primary finish shines in. The Colors page sets it for you.
paint2_specular|{ADV}|Secondary Sheen|The color the secondary finish shines in. The Colors page sets it for you.
paint3_specular|{ADV}|Third Sheen|The color the third finish shines in. The Colors page sets it for you.
paint4_specular|{ADV}|Fourth Sheen|The color the fourth finish shines in.
paint1_clearcoat|{ADV}|Primary Clear Coat|The clear layer over the primary color.
paint2_clearcoat|{ADV}|Secondary Clear Coat|The clear layer over the secondary color.
paint3_clearcoat|{ADV}|Third Clear Coat|The clear layer over the third color.
wear_engine|{ADV}|Engine Wear|How worn the engine looks.
engine_wear|{ADV}|Engine Wear 2|How worn the parts around the engine look.
wear_tires|{ADV}|Tire Wear|How worn the tires look.
wear_wheels|{ADV}|Wheel Wear|How worn the wheels look.
wear_interior|{ADV}|Interior Wear|How worn the interior looks.
wear_bodywork|{ADV}|Body Wear|How worn the body looks.
082BEB2B|{ADV}|Exhaust Wear|How worn the exhaust looks.
6333473D|{ADV}|Paint Wear 1|How faded and scratched the paint is.
4240F27E|{ADV}|Paint Wear 2|How faded and scratched the second paint is.
086FAB61|{ADV}|Body Rust|Rust and dirt over the whole body.
"""

# Slots it had: a better name and group where one is needed (else empty), and what each does.   name now | group | name | description
OLD = f"""
Rims||Wheels|The wheel and tire as one piece.
Engine|||More power: the vehicle speeds up faster.
Brakes|||The vehicle stops sooner.
Transmission|||Faster gear changes.
Suspension|||How low or high the vehicle sits, next to its standard height. The lowest can rest on the ground.
Nitrous / Boost||Nitrous|A short burst of power.
Engine Tune|||How the engine is set up.
Body Armour|||The body takes more hits.
Tyre Armour||Tire Armor|Tires that bullets don't burst.
Weight||Weight Reduction|A lighter vehicle speeds up, stops and turns better.
Drivetrain|||Which wheels the engine drives.
Induction||Hood Air Intake|Blowers and filters that stick out of the hood.
Air Intakes||Engine Bay Air Intake|The air filters and covers in the engine bay.
Race Prep||Race & Lift Kits|Whole setups: for the track, for drifting or lifted for off-road.
Pro Builds|||Complete performance setups made by the game's mod shops.
Air Filter|||The filter the engine breathes through.
Camshafts|||The shafts that open the engine's valves.
Cooling|||Keeps the engine cool.
Cylinder Head|||The top of the engine.
Performance Exhaust|||An exhaust that lets the engine breathe.
Exhaust Manifold|||The pipes between the engine and the exhaust.
Fuel System|||How the fuel gets to the engine.
Ignition|||What lights the fuel in the engine.
Intake Manifold|||The pipes that bring air to the engine.
Pistons|||What the fuel pushes inside the engine.
Valves|||What lets air in and smoke out of the engine.
Wheel Size|||How big all the wheels are, tires included.
Wheel Size (Front)|||How big the front wheels are, tires included.
Wheel Size (Rear)|||How big the rear wheels are, tires included.
Rim Size|||How big the rims are. Bigger rims leave less tire.
Rim Size (Front)|||How big the front rims are.
Rim Size (Rear)|||How big the rear rims are.
Wheel Width|||How wide all the wheels are.
Wheel Width (Front)|||How wide the front wheels are.
Wheel Width (Rear)|||How wide the rear wheels are.
Camber|||How much all the wheels lean.
Camber (Front)|||How much the front wheels lean.
Camber (Rear)|||How much the rear wheels lean.
Track Width|||How far apart the left and right wheels are.
Track Width (Front)|||How far apart the front wheels are.
Track Width (Rear)|||How far apart the rear wheels are.
Rim Offset|||How deep the rims sit in the wheels.
Rim Offset (Front)|||How deep the front rims sit in the wheels.
Rim Offset (Rear)|||How deep the rear rims sit in the wheels.
Wheel Spacing|||How far the wheels stick out.
Wheel Spacing (Front)|||How far the front wheels stick out.
Wheel Spacing (Rear)|||How far the rear wheels stick out.
Ride Height (Front)|||How high the front sits.
Ride Height (Rear)|||How high the rear sits.
Tires|||The tires on all the wheels.
Tires (Rear)|||The tires on the rear wheels.
Tire Sidewall|||The side of the tires.
Tire Tread|||The pattern of the tires.
Tire Grip|||How well the tires hold the road.
Tire Removal||Remove Tires|Wheels without tires.
Tire Lettering|||The writing on the side of the tires.
Center Caps|||The caps in the middle of the rims.
Rim Cap Stickers||Center Cap Stickers|Stickers on the caps in the middle of the rims.
Rim Livery|||The design on the rims.
Rim Colorway||Rim Color Set|All the colors of the rims in one step.
Factory Rims|||The rims the maker offers for this model.
Rim Paint Type||Rim Finish|How the paint of the rims shines.
Brake Discs|||The discs in the wheels.
Calipers||Brake Calipers|The calipers that hold the brake discs.
Caliper Stickers|||The writing on the brake calipers.
Caliper Angle (Front)|||Where on the disc the front calipers sit.
Caliper Angle (Rear)|||Where on the disc the rear calipers sit.
Brake Sets|||Discs and calipers that belong together.
Primary Paint|||The color of most of the vehicle. The Colors page has them all by name.
Secondary Paint|||The second color, shown on a few vehicles only.
Pearlescent / Third Paint||Third Paint|The third color, shown on a few vehicles only.
Fourth Paint|||The fourth color, shown on a few vehicles only.
Fifth Paint|||The fifth color, shown on a few vehicles only.
Primary Premix||Primary Paint Mix|A ready mix of color and finish for the primary paint.
Secondary Premix||Secondary Paint Mix|A ready mix of color and finish for the secondary paint.
Third Premix||Third Paint Mix|A ready mix of color and finish for the third paint.
Fourth Premix||Fourth Paint Mix|A ready mix of color and finish for the fourth paint.
Fifth Premix||Fifth Paint Mix|A ready mix of color and finish for the fifth paint.
Factory Paint|||The paints the maker offers for this model.
Paint Type||Factory Paint Finish|How the maker's paint shines.
Livery / Wrap||Livery|The design over the whole vehicle.
Livery Layer 2||Second Livery|A second design over the first one.
Trim||Trim Set|The colors of the strips and details of the body in one step.
Stickers||Sticker Set|A set of stickers for the whole vehicle.
Sticker||Single Sticker|One sticker.
Partner Tags||Crew Tags|The tags of a crew or a sponsor.
Boat Name|||The name written on the boat.
Boat Number|||The number written on the boat.
Boat Number Removal||Remove Boat Number|The boat without its number.
Sign Colour||Sign Color|The color of the writing on the vehicle.
Emergency Number|||The number on police cars, ambulances and fire trucks.
Flight Number|||The number on the aircraft.
Taxi Number|||The number on the taxi.
Train Number|||The number on the train.
Bus Route Signs|||Where the sign on the bus says it goes.
Dealer Window Banner|||The dealer's banner in the window.
Dealer Price Sticker|||The dealer's price in the window.
Dealer Window Sticker|||The dealer's sticker in the window.
Headlight Stickers|||Stickers on the headlights.
Outboard Stickers|||Stickers on the boat's motor.
Train Route Signs|||Where the sign on the train says it goes.
Truck Back Stickers|||Stickers on the back of the truck.
Warning Stickers|||Warnings, like those on trucks.
L Plate||Learner Plate|The plate of someone learning to drive.
Side Window Stickers|||Stickers in the side windows.
Windscreen Stickers||Windshield Stickers|Stickers in the windshield.
Rear Window Stickers|||Stickers in the rear window.
Sun Strip|||The strip along the top of the windshield.
Rear Window Decal (Pickup)|||The picture in a pickup's rear window.
Rear Window Decal (Small)|||A small picture in the rear window.
Rear Window Decal (Medium)|||A medium picture in the rear window.
Rear Window Decal (Large)|||A large picture in the rear window.
Rear Window Decal (Full)|||A picture over the whole rear window.
Bike Colorway||Bike Color Set|All the colors of the bike in one step.
Bike Engine Colorway||Bike Engine Color Set|All the colors of the bike's engine in one step.
Bike Exhaust Colorway||Bike Exhaust Color Set|The colors of the bike's exhaust in one step.
Bike Trim Colorway||Bike Trim Color Set|The colors of the bike's details in one step.
Boat Paint Layout|||Which part of the boat has which color.
Aero Cover Stickers|||Stickers on the aero covers.
Badge Stickers|||Stickers in place of the badges.
Spoiler Stickers|||Stickers on the spoiler.
Sticker Pack|||Several stickers in one step.
Hood|||The panel over the engine.
Trunk|||The lid at the back.
Front Bumper|||The bumper at the front.
Rear Bumper|||The bumper at the back.
Side Skirts|||The panels under the doors.
Spoiler|||The wing at the back.
Fenders||Wide Fenders|The panels over the wheels.
Roof|||The roof.
Doors|||The doors.
Aero||Aero Covers|Covers that help the air go around the vehicle.
Aerials|||The aerials.
Bull Bars|||The bars in front of the grille.
Snorkel|||Lets the engine breathe in deep water.
Towing|||What the vehicle tows with.
Truck Bed|||The bed of the truck.
Cargo||Roof & Bed Cargo|What the vehicle carries on it.
Curb Feelers|||The wires that touch the curb before the rim does.
Badges|||The maker's badges.
Plaques|||The plaque behind the window, as on lowriders.
Exhaust|||The pipes at the back.
Exhaust Flames|||The flames that come out of the exhaust.
Exterior Props||Things on the Vehicle|What lies or hangs on the outside.
Bodywork||Body Color Set|The colors of the body's parts in one step.
Chassis||Frame Color Set|The colors of the frame in one step.
Styling||Matching Styles|Small parts that go with others: the game changes them for you.
Windows||Window Type|Which windows the vehicle has.
Factory Suspension|||The suspension the maker gave it.
Factory Truck Bed|||The truck bed the maker gave it.
Headlights|||The headlights.
Rim Lights|||Lights in the rims.
Roof Lights|||Lights on the roof.
Bed Lights|||Lights in the truck bed.
Headlight Tint|||The color of the glass over the headlights.
Tail Light Tint|||The color of the glass over the tail lights.
Searchlight|||The light you can turn.
Window Tint (Front)|||How dark the front side windows are.
Windscreen Tint||Windshield Tint|How dark the windshield is.
Window Tint (Rear)|||How dark the rear side windows are.
Rear Windscreen Tint||Rear Window Tint|How dark the rear window is.
Window Tint Layout||Window Tint Set|All the windows in one step.
Window Tint 1|||The tint of the first set of windows.
Window Tint 2|||The tint of the second set of windows.
Window Tint 3|||The tint of the third set of windows.
Factory Window Tint|||The tint the maker offers.
Interior||Interior Trim|What the inside looks like.
Seats|||The seats.
Steering Wheel|||The steering wheel.
Steering Wheel Stickers||Steering Wheel Badge|The badge on the steering wheel.
Steering Rack|{PERF}||How quickly the wheels turn.
Speakers|||The speakers.
Radio|||The radio.
Interior Props||Things Inside|What lies or hangs inside.
Door Props||Things in the Doors|What is in the pockets of the doors.
Engine Bay Colorway|{PAINT}|Engine Color Set|The colors of the engine bay in one step.
Engine Bay Layout|{PAINT}|Engine Finish Set|How the parts of the engine bay shine.
Interior Colorway||Interior Color Set|All the colors of the interior in one step.
Interior Layout||Interior Color Layout|Which part of the interior has which color.
Tracker|||The tracker that tells the owner or the police where it is.
Sirens|||The sirens.
Interior Sirens|||The flashing lights behind the windows.
Light Bar|||The bar with the lights on the roof.
Siren Sound|||How the siren sounds.
Plate Text|||What the plate says.
Plate Style|||The plate's style.
Animscript Boat Radar||Boat Radar Motion|Whether the boat's radar turns.
Animscript Boat Wind||Boat Wind Motion|How things on the boat move in the wind.
Damage Scale||Damage Taken|How easily the vehicle is damaged.
Dirt|||How dirty the vehicle is.
Flag|||The flag.
Rental||Rental Car Marks|What a rental car has on it.
Spec Level||Equipment Level|Which equipment the vehicle came with.
Taxi Ads Anim||Taxi Ads (Moving)|The moving ads on a taxi.
Taxi Ads Disable Slots||Taxi Ads Off|A taxi without its ads.
Taxi Ads Static||Taxi Ads|The ads on a taxi.
Wear||Overall Wear|How worn the whole vehicle looks.
Wear Lock||Keep Wear|Whether the vehicle stays as worn as it is.
"""

# The parts the game has no name for, only a number, had their file's name: "Modshop Styling Dependant 11".
# family now | plain name (the number stays)
FAMILIES = {
    "Interior Color Swatch1": "Interior Color", "Interior Color Swatch2": "Interior Color", "Interior Color Swatch3": "Interior Color",
    "Interior Respray": "Interior Color Part", "Boat Interior Respray": "Boat Interior Color Part", "Exterior Respray": "Body Color Part",
    "Boat Respray": "Boat Color Part", "Chassis Respray": "Frame Color Part", "Rim Respray": "Rim Color Part",
    "Interior Colorway": "Interior Color Set", "Rim Colorway": "Rim Color", "Engine Bay Colorway": "Engine Color Set",
    "Bike Engine Colorway": "Bike Engine Color Set", "Bike Trim Colorway": "Bike Trim Color Set", "Bike Exhaust Colorway": "Bike Exhaust Color Set",
    "Factory Interior Config": "Factory Interior", "Factory Interior Configs Trim": "Factory Interior Trim",
    "Factory Interior Configs Seat": "Factory Seats", "Factory Interior Configs Steering": "Factory Steering Wheel",
    "Factory Trim Preset": "Factory Trim", "Factory Wheel Layout": "Factory Wheel Colors", "Factory Wheel Dependant": "Factory Wheel Detail",
    "Factory Engine Colourway": "Factory Engine Colors", "Factory Engine Rotor Layout": "Factory Rotor Colors",
    "Factory Bike Forks Colourway": "Factory Fork Colors", "Factory Paints Dependant": "Factory Paint Detail",
    "Factory Paints Livery": "Factory Livery Paint", "Factory Paints Boat Layout": "Factory Boat Paint",
    "Engine Bay Finish": "Engine Finish", "Engine Bay Layout": "Engine Finish Set", "Respray Engine Option": "Engine Color",
    "Respray Engine Options Motorbike": "Bike Engine Color", "Respray Engine Options Boat": "Boat Engine Color",
    "Respray Engine Options Flyer": "Aircraft Engine Color", "Respray Interior Material": "Interior Material",
    "Respray Interior Options Motorbike": "Bike Seat Color", "Respray Interior Options Flyer": "Aircraft Interior Color",
    "Respray Exterior Options Motorbike": "Bike Body Color", "Respray Exterior Options Flyer": "Aircraft Body Color",
    "Respray Exterior Options Softtop": "Soft Top Color", "Respray Chassis Suspension Options Motorbike": "Bike Suspension Color",
    "Respray Truckbed Option": "Truck Bed Color", "Respray Wheel Rim1": "Rim Color", "Respray Wheel Rim2": "Second Rim Color",
    "Respray Wheel Rim3": "Third Rim Color", "Modshop Styling": "Matching Style", "Modshop Styling Dependant": "Matching Detail",
    "Modshop Styling Seat Dependant": "Matching Seat Detail", "Modshop Styling Sticker": "Matching Sticker",
    "Interior Colormatch Stitching": "Matching Stitching", "Interior Colormatch Exterior": "Matching Interior Color",
    "Interior Colormatch Material": "Matching Interior Material", "Interior Colormatch Softop": "Matching Soft Top",
    "Exterior Colormatch Trim": "Matching Trim Color", "Tyre Preset": "Tire Set", "Tyre Drift": "Drift Tires", "Tyre Muscle": "Muscle Tires",
    "Tyre Rally": "Rally Tires", "Tyre Offroad": "Off-Road Tires", "Tyre Quad Offroad": "Quad Off-Road Tires", "Tyre Drag": "Drag Tires",
    "Tyre Bicycle Bmx": "BMX Tires", "Brake Preset": "Brake Set", "Brakedisc": "Brake Disc", "Propset Cargo": "Cargo Set",
    "Aerial Lr Mnt": "Lowrider Aerial Mount", "Aerial Histr": "Racing Aerial", "Int Cage Histr": "Racing Roll Cage", "Frame Derby": "Derby Cage",
    "Exhaust Offr": "Off-Road Exhaust", "Front Bumper Offr": "Off-Road Front Bumper", "Rear Bumper Offr": "Off-Road Rear Bumper",
    "Front Bumper Derby": "Derby Front Bumper", "Hood Catches Derby": "Derby Hood Catches", "Nplate Derby": "Derby Plate",
    "Int Acc Deliveryshelving": "Delivery Shelves", "Int Acc Cabinet": "Cabinet", "Int Acc Plantrack": "Plant Rack",
    "Pol Cargo Partition": "Police Partition", "Sign Taxi Cv": "Taxi Sign", "Adboard Taxi Cv": "Taxi Ad Board", "Roofext Taxi Cv": "Taxi Roof Sign",
    "Roofext Taxi C": "Taxi Roof Sign", "Bootaccess Taxi C": "Taxi Trunk Box", "Roof Utilityrack": "Utility Roof Rack",
    "Tb Acc Offr": "Off-Road Bed Rack", "Tb Acc Uni Rack": "Bed Rack", "Truckbed Offr": "Off-Road Truck Bed", "Roof Att Offr Mnt": "Off-Road Roof Mount",
    "Sticker Truckback Graffiti": "Truck Back Graffiti", "Damaged Bon Mesh": "Damaged Hood Mesh", "Vehicletags Mod": "Crew Tag",
    "Wheel Set Wheelspacing R": "Rear Wheel Spacing", "Wheel Set Wheelsize": "Wheel Size Set", "Police Platereader": "Plate Reader",
    "Seat Lf Race": "Racing Driver's Seat", "Seat Rf Race": "Racing Passenger's Seat", "Seat Lf Retro": "Retro Driver's Seat",
    "Seat Lf Hiend": "Luxury Driver's Seat", "Seat Rf Hiend": "Luxury Passenger's Seat", "Seat Lf Offr": "Off-Road Driver's Seat",
    "Seat Rf Offr": "Off-Road Passenger's Seat", "Seat Rf Street": "Street Passenger's Seat", "Seat Rf Lrdonk": "Donk Passenger's Seat",
    "Towhook Small": "Small Tow Hook", "Towhook Large": "Large Tow Hook", "Towhook Xsmall": "Extra Small Tow Hook",
    "Stickers Wheel Rim": "Rim Sticker", "Rearbox": "Rear Box", "Rim Quad": "Quad Rim", "Rim Truck": "Truck Rim", "Rim Retro": "Retro Rim",
    "Rim Industrial": "Industrial Rim", "Bullbar Heavy": "Heavy Bull Bar", "Bullbar Light": "Light Bull Bar", "Bullbar": "Bull Bar",
    "Damaged Door Dside R": "Damaged Rear Left Door", "Damaged Door Pside R": "Damaged Rear Right Door", "Damaged Wing L": "Damaged Front Left Fender",
    "Damaged Foot Step L": "Damaged Left Step", "Damaged Foot Step R": "Damaged Right Step", "Damaged Tool Box L": "Damaged Left Tool Box",
    "Damaged Tool Box R": "Damaged Right Tool Box", "Damaged Headlightcase Lf": "Damaged Left Headlight", "Damaged Headlightcase Rf": "Damaged Right Headlight",
    "Chassis": "Frame Colors", "Bodywork": "Body Colors", "Paint Type": "Paint Finish", "Exterior Colormatch Neon": "Matching Neon",
    "Offr Arches": "Off-Road Wheel Arches", "Rim Aerocover Motorbike F": "Front Aero Cover", "Rim Aerocover Motorbike R": "Rear Aero Cover",
    "Roof Spoiler Histr": "Racing Roof Spoiler", "Trunk Spoiler Histr": "Racing Trunk Spoiler", "Whaletail Intake": "Whale Tail Intake",
    "Centerconsole Mod": "Custom Center Console", "Bumfaccess Taxi C": "Taxi Rear Bumper Guard", "Emg Ext Body R": "Rear Emergency Equipment",
    "Reflector Body1": "Body Reflectors", "Reflector Bumr1": "Rear Bumper Reflectors", "Weap Lf2": "Left Weapon", "Weap Rf1": "Right Weapon",
    "Pol Seat1": "Police Seat", "Bucket Mod": "Bucket", "Nobucket Mod": "No Bucket", "Offr Mudguards": "Off-Road Mudguards",
    "Rear Extras Offrbk": "Off-Road Rear Extras", "Mudguard R Allbk": "Rear Mudguard", "Siren Roofbar1": "Roof Siren Bar",
}

# Slots still without a name: what the family of most of their parts is about.   plain family (start of it) | name of the slot
AREAS = [
    ("Boat Interior", "Boat Interior Color Area"), ("Boat Engine", "Boat Engine Color Area"), ("Boat Color", "Boat Color Area"),
    ("Factory Boat Paint", "Boat Color Area"), ("Bike Engine", "Bike Engine Color Area"), ("Bike Exhaust", "Bike Exhaust Color Area"),
    ("Bike Trim", "Bike Trim Color Area"), ("Bike Seat", "Bike Seat Color Area"), ("Bike Body", "Bike Body Color Area"),
    ("Bike Suspension", "Bike Suspension Color Area"), ("Factory Fork", "Bike Fork Color Area"), ("Aircraft Engine", "Aircraft Engine Color Area"),
    ("Aircraft Interior", "Aircraft Interior Color Area"), ("Aircraft Body", "Aircraft Body Color Area"), ("Engine", "Engine Color Area"),
    ("Factory Engine", "Engine Color Area"), ("Factory Rotor", "Rotor Color Area"), ("Interior", "Interior Color Area"),
    ("Factory Interior", "Interior Color Area"), ("Factory Seats", "Seat Color Area"), ("Factory Steering", "Steering Wheel Color Area"),
    ("Matching Interior", "Interior Color Area"), ("Matching Seat", "Seat Detail"), ("Matching", "Matching Detail"),
    ("Frame Color", "Frame Color Area"), ("Frame Colors", "Frame Color Area"), ("Rim Color", "Rim Color Area"), ("Factory Wheel", "Rim Color Area"),
    ("Truck Bed Color", "Truck Bed Color Area"), ("Factory Truck Bed", "Truck Bed Color Area"), ("Body Color", "Body Color Area"),
    ("Factory Trim", "Body Color Area"), ("Factory Paint", "Body Color Area"), ("Factory Livery", "Body Color Area"), ("Body Colors", "Body Color Area"),
    ("Light", "Light Detail"), ("Style", "Style Detail"), ("Tire Set", "Tire Detail"), ("Paint", "Paint Layer"),
]
AREA_ABOUT = "A small part of the vehicle with a color or shape of its own."
MATCH_ABOUT = "A small part that goes with others: the game changes it for you."
WEAR_ABOUT = "Rust, scratches and dirt on one part of the vehicle."
RESTORE_ABOUT = "Takes the rust and the damage off this part."
DAMAGE_ABOUT = "A part as it looks after a crash."


def joaat(s):
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xFFFFFFFF
        h = (h + (h << 10)) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h + (h << 3)) & 0xFFFFFFFF
    h ^= h >> 11
    return (h + (h << 15)) & 0xFFFFFFFF


def rows(text):
    return [r.split("|") for r in text.strip().split("\n")]


def new_slots():
    """hash -> (group, name, description)"""
    out = {}
    for key, group, name, about in rows(NEW):
        h = key if re.fullmatch(r"[0-9A-F]{8}", key) else f"{joaat(key):08X}"
        assert h not in out, f"{key} twice"
        out[h] = (group, name, about)
    return out


NUMBER = re.compile(r"\s*#?\d+[a-z]?\b")
FAMILY = sorted(FAMILIES, key=len, reverse=True)


def plain(name):
    for f in FAMILY:
        if name == f or (name.startswith(f + " ") and re.match(r"\s#?\d", name[len(f):])):
            return FAMILIES[f] + name[len(f):]
    return name


def derived(names):
    """A slot's name and description from its parts' (plain) names."""
    fam = collections.Counter(NUMBER.sub("", n).strip() for n in names)
    top = min(fam, key=lambda f: (-fam[f], f))
    if sum(n for f, n in fam.items() if f.endswith("Overlay")) * 2 > len(names):
        return "Wear Layer", WEAR_ABOUT
    if top.startswith("Damaged"):
        return top, DAMAGE_ABOUT
    if top.startswith("Restore"):
        return top, RESTORE_ABOUT
    for start, name in AREAS:
        if top.startswith(start):
            return name, MATCH_ABOUT if start.startswith("Matching") else AREA_ABOUT
    return top or "Detail", AREA_ABOUT


# Parts by what they do, measured in game on two vehicles with the part on and off: item hash -> name. The ride height
# parts are the same sixty for every car, a centimetre apart; the factory engine stages raise the top speed one by one.
MEASURED = {
    "36061667": "Lowered 30 cm", "103049D4": "Lowered 29 cm", "01E6AD41": "Lowered 28 cm", "C725B7BC": "Lowered 27 cm",
    "204D6A0E": "Lowered 26 cm", "E85B7A27": "Lowered 25 cm", "DA9CDEAA": "Lowered 24 cm", "7C2C21CA": "Lowered 23 cm",
    "6D6A8447": "Lowered 22 cm", "355B942E": "Lowered 21 cm", "8FB548DC": "Lowered 20 cm", "4C773C35": "Lowered 19 cm",
    "3AB998BA": "Lowered 18 cm", "28EB751E": "Lowered 17 cm", "1732D1AD": "Lowered 16 cm", "8602AF4B": "Lowered 15 cm",
    "73B70AB4": "Lowered 14 cm", "6A7E7843": "Lowered 13 cm", "502A439B": "Lowered 12 cm", "5D36DE10": "Lowered 11 cm",
    "6D067DAF": "Lowered 10 cm", "E46BEB24": "Lowered 9 cm", "B6A20F91": "Lowered 8 cm", "0944B4CD": "Lowered 7 cm",
    "D32F48AB": "Lowered 6 cm", "2E337EAA": "Lowered 5 cm", "F865130E": "Lowered 4 cm", "31C205C7": "Lowered 3 cm",
    "1BF8DA35": "Lowered 2 cm", "5AAC579B": "Lowered 1 cm", "A43DC78E": "Standard Height", "96B2AC78": "Raised 1 cm",
    "87D10EB5": "Raised 2 cm", "6A52D3B9": "Raised 3 cm", "203B4013": "Raised 4 cm", "37106DBD": "Raised 5 cm",
    "4BEF977B": "Raised 6 cm", "5A7A3490": "Raised 7 cm", "DF853EA8": "Raised 8 cm", "756154F6": "Raised 9 cm",
    "270FB850": "Raised 10 cm", "1AE61FFD": "Raised 11 cm", "BCB963A5": "Raised 12 cm", "AE72C718": "Raised 13 cm",
    "602D2A8E": "Raised 14 cm", "51EF8E13": "Raised 15 cm", "ED21C475": "Raised 16 cm", "A0DD2BF1": "Raised 17 cm",
    "92A38F7E": "Raised 18 cm", "5C912476": "Raised 19 cm", "B7E8DB30": "Raised 20 cm", "5AA020A0": "Raised 21 cm",
    "513E0DDC": "Raised 22 cm", "7EFDE95B": "Raised 23 cm", "F5A5D6A5": "Raised 24 cm", "A49B3495": "Raised 25 cm",
    "960C9778": "Raised 26 cm", "C418738F": "Raised 27 cm", "DDFF275C": "Raised 28 cm", "597180F7": "Raised 29 cm",
    "A2250F50": "Engine Finish Set 1", "075449EB": "Factory Brakes 1", "1890EC64": "Factory Brakes 2", "CF4C59E0": "Factory Brakes 3",
    "13910C13": "Factory Engine Stage 1", "21D5A89C": "Factory Engine Stage 2", "EAB2BA57": "Factory Engine Stage 3", "390A5705": "Factory Engine Stage 4",
}


def main():
    path, slots_path = sys.argv[1:3]
    lines = open(path, encoding="utf-8").read().split("\n")
    slot_of = dict(l.split()[:2] for l in open(slots_path, encoding="utf-8") if len(l.split()) >= 2)
    old = {n: (g, new, about) for n, g, new, about in rows(OLD)}
    renamed = {new: (g, new, about) for g, new, about in old.values() if new}
    new = new_slots()
    out, have, parts, missed, last, seen = [], set(), collections.defaultdict(list), [], 0, set()
    for l in lines:
        p = l.split("|")
        if l.startswith("S|"):
            h, group, name = p[1:4]
            if h in new or (len(p) > 4 and name not in old and name not in renamed):
                continue  # written again below
            have.add(h)
            row = old.get(name) or renamed.get(name)
            if not row:
                missed.append(name)
            g, n, about = row or ("", "", "")
            out.append("|".join(["S", h, g or group, n or name, about]))
            last = len(out)
        elif l.startswith("P|"):
            p[2] = MEASURED.get(p[1], plain(p[2]))
            seen.add(p[1])
            out.append("|".join(p))
            if p[1] in slot_of:
                parts[slot_of[p[1]]].append(p[2])
        else:
            out.append(l)
    add = [f"S|{h}|{g}|{n}|{a}" for h, (g, n, a) in new.items()]
    rest = collections.defaultdict(list)
    for h, names in parts.items():
        if h not in have and h not in new and re.fullmatch(r"[0-9A-F]{8}", h) and int(h, 16) not in (0, 0xFFFFFFFF):
            name, about = derived(names)
            if name in old:
                name, about = old[name][1] or name, old[name][2]
            rest[name].append((-len(names), h, about))
    taken = {l.split("|")[3] for l in out if l.startswith("S|")} | {n for _, n, _ in new.values()}
    for name in sorted(rest):
        many = len(rest[name]) > 1 or name in taken
        for i, (_, h, about) in enumerate(sorted(rest[name]), 2 if name in taken else 1):
            group = BODY if name.startswith("Restore") else LIGHTS if name.startswith("Light Detail") else ADV
            add.append(f"S|{h}|{group}|{name}{f' {i}' if many else ''}|{about}")
    out[last:last] = add
    text = "\n".join(out).replace("# S|slot hash|group|name: a mod slot", "# S|slot hash|group|name|what it does: a mod slot")
    open(path, "w", encoding="utf-8", newline="\n").write(text)
    print(f"{len(have)} slots described, {len(new)} named, {len(add) - len(new)} named after their parts; no description: {missed or 'none'}")


if __name__ == "__main__":
    main()
