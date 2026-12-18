# Sketchfab Phase 5A props (CC BY 4.0)

Downloaded free from Sketchfab on 2026-12-17. Each model is licensed CC BY 4.0: credit its author, link the licence and mark the changes. Not relicensed under the project's code licence.

Every change is made by the deterministic headless Blender script `SourceData/ThirdParty/Blender/p5a_props.py` (no generative AI): it bakes each model into one static mesh in metres, keeps one base-colour image per material (normal, roughness and emission maps are dropped; the Demo art material reads the base colour only) and writes glTF with JPEG images. Real brand marks and logos are painted out with flat panel colour.

This folder holds the 15 originals unchanged (Git LFS). The processed copies live in `SourceData/Art/SketchfabP5A` (listed in `SourceData/Art/art_assets.json`, pack `sketchfab-p5a`) and import as `/Game/Lockdown/Art/Props/<id>`. Two more models of the set carry the Sketchfab NoAI tag and stay local-only (pack `sketchfab-p5a-noai` in `SourceData/ThirdParty/third_party_assets.json`).

## 01_emblem_spraycan → `p5a_emblem_spraycan`

- Title: "Spray Paint Can" (https://sketchfab.com/3d-models/spray-paint-can-7223f972a1b44194abdc8f84b896086d)
- Author: Isuk (https://sketchfab.com/Isuk)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `01_emblem_spraycan.glb`, 3367344 bytes, SHA-256 `f5cfa7f78fb825d6a7fe02a41f32a3046582974b75ce294bef39640556b41dc1`, 4324 faces
- Processed: 4324 triangles, 13.1 x 13.1 x 48.0 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Deleted the studio backdrop sphere (Icosphere); baked the armature pose into one static mesh; recoloured the label texture to a gold ramp by luminance (gold-chrome look; metallic 1 in the glTF); scaled to 48 cm tall; origin at the bottom centre.
- Credit: This work is based on "Spray Paint Can" (https://sketchfab.com/3d-models/spray-paint-can-7223f972a1b44194abdc8f84b896086d) by Isuk (https://sketchfab.com/Isuk) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 02_gate_turnstile → `p5a_gate_turnstile`

- Title: "Subway Turnstile" (https://sketchfab.com/3d-models/subway-turnstile-eed7f05ffcff4251a3f1cbef98342093)
- Author: Gunnar Correa (https://sketchfab.com/gunnarcorrea)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `02_gate_turnstile.glb`, 1201484 bytes, SHA-256 `952cbf84911f1d77cf035346cf4f86b940b72bfbc71d93799223a5952210bd52`, 1872 faces
- Processed: 1872 triangles, 81.3 x 134.1 x 105.6 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Source stored metres as centimetres: scaled by 1/100 (about 106 cm tall) and floored to Z = 0, centred on its footprint; joined into one mesh; kept base-colour images only.
- Credit: This work is based on "Subway Turnstile" (https://sketchfab.com/3d-models/subway-turnstile-eed7f05ffcff4251a3f1cbef98342093) by Gunnar Correa (https://sketchfab.com/gunnarcorrea) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 03_airdrop_delivery_bag → `p5a_airdrop_bag`

- Title: "Magnit insulated bag" (https://sketchfab.com/3d-models/magnit-insulated-bag-3527644bfd5f4d338b407b0aa718e589)
- Author: PepeGames (https://sketchfab.com/PepeGames)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `03_airdrop_delivery_bag.glb`, 1768928 bytes, SHA-256 `bdf3bfae0c1245a02e439d7b0a369b6ed8f6615ee446cbf819b02e39f7206bb2`, 8224 faces
- Processed: 1558 triangles, 78.9 x 80.0 x 91.1 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Deleted the backdrop sphere (Icosphere); baked the armature pose; painted out the real Magnit logo and wordmark (front panel and both side marks) and a printed serial number, and recoloured the red shell to a Fogport orange delivery livery with a white-and-teal fog-wave mark; scaled to 80 cm wide; front panel turned onto +X; origin at the bottom centre.
- Credit: This work is based on "Magnit insulated bag" (https://sketchfab.com/3d-models/magnit-insulated-bag-3527644bfd5f4d338b407b0aa718e589) by PepeGames (https://sketchfab.com/PepeGames) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 04a_locker_smart → `p5a_locker_smart`

- Title: "Pick Locker (Parcel Locker Station)" (https://sketchfab.com/3d-models/pick-locker-parcel-locker-station-0354ddbcd791427d808b1f61382dc221)
- Author: prakashph (https://sketchfab.com/prakashph)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `04a_locker_smart.glb`, 20010152 bytes, SHA-256 `9808edd9103caa37ce1a612491696fd288ff0cf1c13a8358310e98173b204a85`, 478332 faces
- Processed: 2995 triangles, 67.4 x 189.2 x 210.0 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Joined the six scan pieces, merged their seams and decimated (collapse, UVs kept) from 478,332 to about 3,000 triangles; the unlit scan image became the base colour; painted out every Pick logo, wordmark, QR/social sign and phone number with the surrounding panel colour; scaled to 210 cm tall; locker doors turned onto +X; origin at the bottom centre.
- Credit: This work is based on "Pick Locker (Parcel Locker Station)" (https://sketchfab.com/3d-models/pick-locker-parcel-locker-station-0354ddbcd791427d808b1f61382dc221) by prakashph (https://sketchfab.com/prakashph) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 04b_cold_locker_iron → `p5a_cold_locker`

- Title: "Old iron safe" (https://sketchfab.com/3d-models/old-iron-safe-8f5ed6f1b2f0400f8630349e7b484a99)
- Author: Kirilllucas (https://sketchfab.com/Kirill_Rostovtsev)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `04b_cold_locker_iron.glb`, 2348960 bytes, SHA-256 `f347c6d93459229d55b2153d928909679085b01cd91f0357d2b15ba0f5cbdd1b`, 1090 faces
- Processed: 1090 triangles, 148.5 x 109.6 x 155.0 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Joined into one mesh; scaled from 5.16 m to 155 cm tall; door turned onto +X; origin at the bottom centre; base-colour image only.
- Credit: This work is based on "Old iron safe" (https://sketchfab.com/3d-models/old-iron-safe-8f5ed6f1b2f0400f8630349e7b484a99) by Kirilllucas (https://sketchfab.com/Kirill_Rostovtsev) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 05a_escort_hardcase → `p5a_escort_case`

- Title: "Pelican Case Game Ready" (https://sketchfab.com/3d-models/pelican-case-game-ready-39d2111d3ef040cb918d31023ad14bab)
- Author: polbrainstorm (https://sketchfab.com/polbrainstorm)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `05a_escort_hardcase.glb`, 3076420 bytes, SHA-256 `11e6b706e1958599b1555057cf9737c9bc3296e8fb9fdd615843c073e2be5b46`, 5032 faces
- Processed: 5032 triangles, 74.7 x 88.0 x 33.9 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Painted out both Pelican label plates and laid black/yellow hazard stripes over them and over the lid top; scaled uniformly from 327.5 x 278.0 x 126.3 units to 88 cm long (about 88 x 75 x 34 cm) on the ground; handle side turned onto +X (the 88 cm length runs along Y); origin at the bottom centre.
- Credit: This work is based on "Pelican Case Game Ready" (https://sketchfab.com/3d-models/pelican-case-game-ready-39d2111d3ef040cb918d31023ad14bab) by polbrainstorm (https://sketchfab.com/polbrainstorm) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 05b_escort_pos_dock → `p5a_escort_dock`

- Title: "Korean POS Checkout Set (한국 계산대 포스기)" (https://sketchfab.com/3d-models/korean-pos-checkout-set-8449da58e7884f07bf4e267d029c56ec)
- Author: jjj0605 (https://sketchfab.com/jjj0605)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `05b_escort_pos_dock.glb`, 1521072 bytes, SHA-256 `be46f78bcb046f3b13347f40e9c609fef2f3a9d19eac6a922507e8bd25bc6a0b`, 8638 faces
- Processed: 6105 triangles, 119.6 x 95.4 x 105.0 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Kept only the POS counter body (drawer, keyboard and screens); removed the receipt printer, card reader and handheld scanner; painted out every brand mark on the terminal; scaled to 105 cm tall; cashier side (drawer and keyboard) turned onto +X; origin at the bottom centre.
- Credit: This work is based on "Korean POS Checkout Set (한국 계산대 포스기)" (https://sketchfab.com/3d-models/korean-pos-checkout-set-8449da58e7884f07bf4e267d029c56ec) by jjj0605 (https://sketchfab.com/jjj0605) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 06_miniflag_banner → `p5a_miniflag_banner`

- Title: "Street advertising banner" (https://sketchfab.com/3d-models/street-advertising-banner-0ddf216bcec1412ea46e1da9aaae8eba)
- Author: Unka II (https://sketchfab.com/UnkaII)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `06_miniflag_banner.glb`, 150448 bytes, SHA-256 `3ec75ea1f2871448c6ba18eb3851a0df837c1cef6662149661fb3ade80231edb`, 80 faces
- Processed: 76 triangles, 28.1 x 112.5 x 250.0 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Deleted the dark glass panes; replaced the advertisement image (AD #1 text) with a plain light cloth image on its own white material slot BannerCloth, which the runtime tints per team; scaled to 250 cm tall; origin at the bottom centre.
- Credit: This work is based on "Street advertising banner" (https://sketchfab.com/3d-models/street-advertising-banner-0ddf216bcec1412ea46e1da9aaae8eba) by Unka II (https://sketchfab.com/UnkaII) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 07_arena_fence_banner → `p5a_arena_fence`

- Title: "Crowd control barrier. Metallic rusty old. Fence" (https://sketchfab.com/3d-models/crowd-control-barrier-metallic-rusty-old-fence-3a3345997371447fb74362c066f254ac)
- Author: Rylae Shylna (https://sketchfab.com/risteralline)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `07_arena_fence_banner.glb`, 2612756 bytes, SHA-256 `57a25350c15090c4b0d58a1921d2ee3135b3a52d55d1ba1338104cc25980a62b`, 2304 faces
- Processed: 1152 triangles, 240.0 x 35.5 x 115.0 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Kept one barrier segment (the yellow one) and removed the second; scaled to 240 cm wide (along X) and 115 cm tall; origin at the bottom centre.
- Credit: This work is based on "Crowd control barrier. Metallic rusty old. Fence" (https://sketchfab.com/3d-models/crowd-control-barrier-metallic-rusty-old-fence-3a3345997371447fb74362c066f254ac) by Rylae Shylna (https://sketchfab.com/risteralline) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 08_rest_dummy_wingchun → `p5a_rest_dummy`

- Title: "Wing Chun Dummy" (https://sketchfab.com/3d-models/wing-chun-dummy-8203d0f2ad4548828dc2045982874e98)
- Author: aleksandarpaskas (https://sketchfab.com/aleksandarpaskas)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `08_rest_dummy_wingchun.glb`, 1724132 bytes, SHA-256 `9f2a63323bae6ee484a607b296cf67c5f2de6192797d65ea8997ebbe66399b9e`, 4308 faces
- Processed: 4308 triangles, 162.6 x 179.8 x 175.0 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Scaled from 143.2 units to 175 cm tall; arms turned onto +X; origin at the bottom centre; base-colour image only.
- Credit: This work is based on "Wing Chun Dummy" (https://sketchfab.com/3d-models/wing-chun-dummy-8203d0f2ad4548828dc2045982874e98) by aleksandarpaskas (https://sketchfab.com/aleksandarpaskas) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 10b_thrown_dirty_sock → `p5a_thrown_sock`

- Title: "Dirty Socks" (https://sketchfab.com/3d-models/dirty-socks-a717efd5da814696a2b4c1876da1bb56)
- Author: robfitzy (https://sketchfab.com/robfitzy)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `10b_thrown_dirty_sock.glb`, 358180 bytes, SHA-256 `5ac246ad89ad33b97ab587c7ff9cf3c4a92b0418d417be838170055c879b1c1b`, 128 faces
- Processed: 128 triangles, 42.0 x 25.4 x 0.5 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Turned its length onto +X; scaled to 42 cm long; centred on the origin.
- Credit: This work is based on "Dirty Socks" (https://sketchfab.com/3d-models/dirty-socks-a717efd5da814696a2b4c1876da1bb56) by robfitzy (https://sketchfab.com/robfitzy) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 10b_thrown_thermos → `p5a_thrown_thermos`

- Title: "Thermos" (https://sketchfab.com/3d-models/thermos-db12f86eea324db298416aeedc7c8ef8)
- Author: Toonz Media Group (https://sketchfab.com/taipl)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `10b_thrown_thermos.glb`, 471124 bytes, SHA-256 `1be255f3b62b1d7fa38e57a72cd98bf681e84a66f273b3f34264e65d64c88c66`, 3708 faces
- Processed: 3708 triangles, 24.5 x 18.3 x 48.0 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Painted out the ISLAND badge with the neighbouring brushed metal; scaled to 48 cm tall; centred on the origin.
- Credit: This work is based on "Thermos" (https://sketchfab.com/3d-models/thermos-db12f86eea324db298416aeedc7c8ef8) by Toonz Media Group (https://sketchfab.com/taipl) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 10b_thrown_boba_tea → `p5a_thrown_boba`

- Title: "Macha Bubble Tea" (https://sketchfab.com/3d-models/macha-bubble-tea-68e89a16259742788160a2b73f982fd8)
- Author: Ethan Buot (https://sketchfab.com/ethan.buot)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `10b_thrown_boba_tea.glb`, 58756 bytes, SHA-256 `1b5367f9ed7982d591dc1145de4703f816f7e145a4e2f5dc45bb6580ef940e33`, 478 faces
- Processed: 478 triangles, 17.6 x 17.6 x 36.0 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Scaled from 3.3 cm to 36 cm tall; centred on the origin.
- Credit: This work is based on "Macha Bubble Tea" (https://sketchfab.com/3d-models/macha-bubble-tea-68e89a16259742788160a2b73f982fd8) by Ethan Buot (https://sketchfab.com/ethan.buot) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 10b_thrown_plastic_stool → `p5a_thrown_stool`

- Title: "Vietnamese Red Plastic Stool — Game-ready PBR" (https://sketchfab.com/3d-models/vietnamese-red-plastic-stool-game-ready-pbr-f07bfecbffa648c3b61227760901942b)
- Author: Saigon Sidewalk Assets (https://sketchfab.com/trangiahung159)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `10b_thrown_plastic_stool.glb`, 465960 bytes, SHA-256 `f508738154e267ada10ef8ff57a15bf3b04e0ebfa8b7cf442f0b1003a36293a0`, 1500 faces
- Processed: 1500 triangles, 50.0 x 50.0 x 40.0 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Scaled to 50 cm across; centred on the origin.
- Credit: This work is based on "Vietnamese Red Plastic Stool — Game-ready PBR" (https://sketchfab.com/3d-models/vietnamese-red-plastic-stool-game-ready-pbr-f07bfecbffa648c3b61227760901942b) by Saigon Sidewalk Assets (https://sketchfab.com/trangiahung159) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.

## 10b_thrown_chalk → `p5a_thrown_chalk`

- Title: "Chalk" (https://sketchfab.com/3d-models/chalk-69d8ae1b8bea4f56a0654f5dedf0b7e8)
- Author: Kroko.blend (https://sketchfab.com/jaromir.ternavskiy)
- Licence: Creative Commons Attribution 4.0 (CC BY 4.0, http://creativecommons.org/licenses/by/4.0/)
- AI input: allowed
- Original: `10b_thrown_chalk.glb`, 163212 bytes, SHA-256 `1e33d9560f072d5e0b10ffd7343c95443722f2e24883196cba168e246c688167`, 648 faces
- Processed: 324 triangles, 30.0 x 7.3 x 8.6 cm (X x Y x Z)
- Changes (Lockdown, 2026-12-17, `SourceData/ThirdParty/Blender/p5a_props.py`): Kept one of the two sticks (the one lying along +X); scaled to 30 cm long; centred on the origin.
- Credit: This work is based on "Chalk" (https://sketchfab.com/3d-models/chalk-69d8ae1b8bea4f56a0654f5dedf0b7e8) by Kroko.blend (https://sketchfab.com/jaromir.ternavskiy) licensed under CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/); modified as above.
