#pragma once
// Which engine each road vehicle of research/cars/cars.md sounds like. A real
// car after an entry is what its engine was chosen from; "figures" means the list
// names none, so torque, weight, gears and drive decided. Change any freely.
#include "profiles.hpp"

namespace motorsport::audio {
struct CarEngine { uint64_t model; EngineId engine; const char* car; };
inline constexpr CarEngine car_engines[]{
    {0x48ae8b3ad2bcf538ull, muscle_v8, "stallion"}, // Oldsmobile Cutlass / Plymouth Barracuda
    {0x5e9e7a5f19dc7a1aull, muscle_v8, "buccaneer"}, // Ford Fairlane / Buick Riviera
    {0x6b51dde796318472ull, muscle_v8, "chino"}, // Lincoln Continental / Chrysler Imperial
    {0xa6476a758597b199ull, muscle_v8, "deviant"}, // AMC Javelin 1972
    {0x89a0fb6c8537830eull, muscle_v8, "gauntlet5"}, // figures
    {0x2f81c06cc0a606b0ull, muscle_v8, "hustler"}, // figures
    {0x263bed25be0a4afaull, muscle_v8, "impaler6"}, // figures
    {0x7d409a35dad5745bull, muscle_v8, "phoenix"}, // Pontiac Firebird
    {0xfd7543f31248ca3aull, muscle_v8, "ruiner"}, // Pontiac Trans Am / Firebird
    {0xc5101d817a676095ull, muscle_v8, "slamvan"}, // 1950s Ford F-Series
    {0x3a3b70bc9faedee9ull, muscle_v8, "yosemite"}, // figures
    {0x1064ea864c37f874ull, muscle_v8, "swamp"}, // figures
    {0x0bf60e4074345147ull, muscle_v8, "picador"}, // figures
    {0x65a46d35b8a9cfadull, muscle_v8, "ganado"}, // Ford Ranchero / Mercury Cougar
    {0x5c47104599aa0b25ull, muscle_v8, "dominatorclassic"}, // figures
    {0x10b562dec1e138aaull, muscle_v8, "dominatorbuggy"}, // 1967 Ford Mustang dune buggy
    {0x72439f02ba1a9ac3ull, muscle_v8, "transgressor"}, // figures
    {0xd15b07ba93b816bdull, muscle_v8, "hermes"}, // figures
    {0x3ff96578a9e94cceull, muscle_v8, "manana"}, // Cadillac Eldorado / Buick LeSabre
    {0xe5735c4129014981ull, muscle_v8, "stanier55"}, // figures
    {0x3d45e1e69ec09232ull, muscle_v8, "tulip"}, // Chevrolet Chevelle Malibu / Oldsmobile Cutlass
    {0x606b327520962239ull, muscle_v8, "tulip2"}, // Chevrolet Malibu
    {0x4d2a4f546914f0a4ull, muscle_v8, "vamos"}, // Chevrolet Nova
    {0xe0e74980beb45423ull, muscle_v8, "devanity"}, // figures
    {0x4491dd0c59ff2889ull, muscle_v8, "sungrazer"}, // figures
    {0x7bc49229355a3150ull, race_v8, "mambagt"}, // Shelby Cobra Daytona Coupe
    {0xd71b36a1bd18a62cull, race_v8, "coquette2"}, // figures
    {0x218ed6596df2b209ull, race_v8, "marshall"}, // Ford Super Duty monster truck
    {0x4d7d198c1208432dull, race_v8, ""}, // figures
    {0x01a1ae9ab2380f78ull, modern_v8, "dominator"}, // Ford Mustang
    {0xc9b18cf6b7ccf553ull, modern_v8, "dominator7"}, // Ford Mustang SVT Cobra R
    {0x72d7bf7ed381ca0cull, modern_v8, "dominator9"}, // figures
    {0xcad62db35e82d608ull, modern_v8, "vectre"}, // Lexus RC F
    {0x4a107770fe63d53aull, modern_v8, "buffalo"}, // Dodge Charger
    {0x006fb8715d528caeull, modern_v8, "buffalo6"}, // Dodge Charger
    {0x3907b800d6180fb1ull, modern_v8, "pmp700"}, // Chrysler 300
    {0xa8f68ce7e46e0d83ull, modern_v8, "impaler5"}, // figures
    {0xf859babfba9680c7ull, modern_v8, "intruder"}, // Infiniti Q45
    {0xeaaf21f38026627dull, modern_v8, "coquette"}, // Chevrolet Corvette C7
    {0x96f79e5e3405b7e9ull, modern_v8, "coquette4"}, // Chevrolet Corvette C8
    {0xac66da55bed1eb5full, modern_v8, "baller2"}, // Range Rover Sport
    {0x1e4c5b339626c217ull, blown_v8, "gauntlet4"}, // Dodge Challenger SRT Demon
    {0x30034415462a23e1ull, blown_v8, "vigero3"}, // Chevrolet Camaro ZL1 (6th generation)
    {0xfd47a5ec186f2e11ull, blown_v8, "vstr"}, // Cadillac CTS-V
    {0x910b1f8191b0be04ull, blown_v8, "jugular"}, // Jaguar XE SV Project 8
    {0xe10ec77986103679ull, blown_v8, "cavalcade3"}, // Cadillac Escalade-V
    {0x81bdc927ee9c8d03ull, truck_v8, "bison"}, // Dodge Ram
    {0x6034e585c058fd02ull, truck_v8, "bison4"}, // figures
    {0x9f29df31fb88898full, truck_v8, "bison900"}, // figures
    {0x090032e09079f6feull, truck_v8, "bison1800"}, // figures
    {0x5003005b5d442414ull, truck_v8, "bobcatxl"}, // Chevrolet C/K
    {0xdeac79748cd8cb2cull, truck_v8, "contender"}, // Toyota Tundra / Ford Raptor
    {0x42dc813eb4c33611ull, truck_v8, "kamacho"}, // Jeep Crew Chief 715
    {0xfdc2384703533c75ull, truck_v8, "rancher"}, // Chevrolet K5 Blazer
    {0x2c53994d504cb073ull, truck_v8, "reclaimer"}, // figures
    {0x272cfea2b47c0a26ull, truck_v8, "reclaimerclassic"}, // figures
    {0x896c98e9e590c2ebull, truck_v8, "yosemite1500"}, // Chevrolet C10
    {0x109c27150483cb0full, truck_v8, "dorado"}, // Dodge Durango
    {0x1226efafee3cce80ull, truck_v8, "granger"}, // Chevrolet Suburban
    {0xeaa63c6e490a96d5ull, truck_v8, "granger3600lx"}, // Chevrolet Suburban
    {0x72373068d9e0599eull, truck_v8, "stanier"}, // Ford Crown Victoria
    {0xbf0a70c52349c98full, truck_v8, "stanierg2"}, // figures
    {0x8db3b5e206eaca67ull, truck_v8, "emperor"}, // figures
    {0xb0be6e84d970fc62ull, truck_v8, "parkland"}, // figures
    {0x6d2e53bdc0867be1ull, truck_v8, "burrito"}, // figures
    {0xf1f7ff01f23fe089ull, truck_v8, "rumpo"}, // Ford E-Series
    {0xfbe64412fd712ce6ull, truck_v8, "speedo"}, // Chevrolet Express
    {0x96e180fbd7265f71ull, truck_v8, "yougaxl"}, // figures
    {0x21d5061307a28edcull, truck_v8, "journey"}, // figures
    {0x071f190f26c024ccull, truck_v8, "moocher"}, // figures
    {0x2e0b7176d1978a5cull, turbo_v8, "dubsta"}, // Mercedes-Benz G-Class
    {0xa01897a6cc17886aull, turbo_v8, "toros"}, // Lamborghini Urus
    {0xd97cb42a0c5cc67dull, turbo_v8, "paragon"}, // Bentley Continental GT
    {0x2334ad44ed971ff4ull, turbo_v8, "schutzen"}, // figures
    {0x40992ee4e6b8203dull, turbo_v8, "baller8"}, // Range Rover
    {0xab50f48174204e80ull, flat_plane_v8, "carbonizzare"}, // Ferrari California
    {0xb6d4dcd1e5accbe0ull, flat_plane_v8, "vitello"}, // figures
    {0xa7f6af9f0637077cull, flat_plane_v8, "cheetah2"}, // figures
    {0x53a3f4ae497e0c3bull, turbo_flat_plane_v8, "furia"}, // Ferrari 488 Pista
    {0xfc18ef4cce88602dull, turbo_flat_plane_v8, "italirsx"}, // Ferrari SF90 Stradale
    {0x9132b1fa6b156c7cull, turbo_flat_plane_v8, "emerus"}, // McLaren Senna
    {0x4892be1f9e76de37ull, viper_v10, "banshee"}, // Dodge Viper
    {0xc5dfeb180225a12aull, even_v10, "tempesta"}, // Lamborghini Huracn
    {0xe2db600c92ac9f01ull, even_v10, "zorrusso"}, // Italdesign Zerouno
    {0x541613f9417c82baull, v12, "infernus2"}, // Lamborghini Diablo
    {0x503d4b6178ed53ffull, turbo_v12, "schafter3"}, // Mercedes-Benz S-Class AMG
    {0xdfedafe6af0544caull, turbo_v12, "jubilee"}, // Rolls-Royce Cullinan
    {0xe35f4c932b2e9c3full, turbo_v12, "windsor2"}, // figures
    {0x98616824b640027aull, w16, "thrax"}, // Bugatti Divo
    {0x45f41128d3e3cce2ull, flat6, "growler"}, // Porsche 718 Cayman
    {0xf061c09618df81f2ull, turbo_flat6, "comet7"}, // Porsche 911 Turbo S Cabriolet 992
    {0xd13c87879edbae35ull, turbo_flat6, "cometretro"}, // Porsche 911 / Porsche 911 930
    {0x17e47fd641c94862ull, boxer4, "sultan"}, // Mitsubishi Lancer Evolution / Subaru Impreza
    {0xe1548070616d0eaaull, air_cooled4, "bfinjection4"}, // Volkswagen Baja Bug
    {0xae4c6db4025ab2feull, air_cooled4, "bandito"}, // figures
    {0x81c17fd1616d25f4ull, i4, "akane"}, // figures
    {0x3e06c57806fdecd2ull, i4, "asterope2"}, // Toyota Camry
    {0xf2ae22b4ff884488ull, i4, "bogan"}, // figures
    {0xd9b8ece077b55d68ull, i4, "grouse"}, // figures
    {0x78bde0055076a5deull, i4, "woodland"}, // figures
    {0xe6d023b848f1a02cull, i4, "rebel"}, // Toyota Hilux
    {0xaebbe86dff3fac68ull, i4, "crawler"}, // figures
    {0xbcaf15c845737bddull, i4, "vivanite"}, // figures
    {0xf5ccdb992ca0bfd0ull, i4, "airtug"}, // figures
    {0x1e24e10baa8f013aull, i4, "forklift"}, // figures
    {0x2c2aed8cdc208c27ull, revvy_i4, "blista2"}, // Honda CR-X
    {0x4c4015feb328af2cull, revvy_i4, "futo"}, // Toyota Corolla AE86 Levin
    {0x4956e53afb9ae09aull, revvy_i4, "sentinelclassic2"}, // figures
    {0x370be17e0b6b7ed5ull, turbo_i4, "sugoi"}, // Honda Civic Type R FK8
    {0xf213540d1a44a7f7ull, turbo_i4, "penumbra"}, // Mitsubishi Eclipse / Audi TT
    {0xab82b7e169e2278eull, turbo_i4, "penumbraff"}, // Mitsubishi Eclipse Mk2 / Eagle Talon
    {0xf6a2671db763f034ull, turbo_i4, "allander"}, // figures
    {0x08b52b6b0c6d8f2cull, turbo_i4, "chavosxs"}, // figures
    {0x1a57dbc37e9f7092ull, turbo_i4, "greta"}, // figures
    {0x973e6181f0d879ddull, turbo_i5, "tailgater2"}, // Audi RS3
    {0x460ae9e4bc7992d1ull, i6, "zion2"}, // figures
    {0xfd9fb6022cd2e727ull, i6, "riataclassic"}, // figures
    {0xb9b9435df4f32ce5ull, i6, ""}, // figures
    {0x9694ffec76339500ull, i6, "youga2"}, // Ford Econoline
    {0x321b763d05866badull, turbo_i6, "cypher"}, // BMW M2 F87
    {0x096412be222f408bull, turbo_i6, "feroci"}, // Toyota Aristo
    {0xd3a19cece719c563ull, turbo_i6, "elegy"}, // figures
    {0x98df87f7f6f8963dull, turbo_i6, "reblagts"}, // figures
    {0xd8ad81c94214c243ull, v6, "fr36"}, // Infiniti G35 Coupe
    {0xebfc100021ce01e2ull, v6, "lasso"}, // figures
    {0xab8a9425d879b1c4ull, v6, "montagne"}, // Ford Explorer
    {0xf8725d4d916c3935ull, v6, "montagnepu"}, // figures
    {0xa50f1e0137dd851full, v6, "montagnexl"}, // figures
    {0xb74b3dc9ef39491eull, v6, "walton"}, // Chevrolet S-10
    {0xfdf0d712cd97f52cull, v6, "hellion"}, // figures
    {0xbfb1b6cf400d352aull, v6, "mesa"}, // Jeep Wrangler
    {0x4baa0f622bbab2adull, v6, "xls"}, // Mercedes-Benz GL-Class
    {0x6ca96923a869ba29ull, v6, "arcturus"}, // figures
    {0xd955dff62d34d472ull, v6, "meritlx"}, // figures
    {0x334a71c4c0f2e29eull, v6, "primo"}, // Pontiac Bonneville
    {0xfc18bb001eeeab2full, v6, "schafters"}, // figures
    {0xb30f87fe30ca5ac0ull, v6, "willard"}, // figures
    {0xafb9906d03f76a66ull, v6, "minivan"}, // figures
    {0x72b512241f9bb986ull, v6, "shifter"}, // figures
    {0xc38702a78b32861bull, v6, "shuttle"}, // figures
    {0x23c17ee8ed35894aull, turbo_v6, "drafter"}, // Audi RS5
    {0x72ff33cb56cbafcbull, turbo_v6, "caracara4x4"}, // Ford F-150 Raptor
    {0x1798b68c10f9c5d6ull, turbo_v6, "riata"}, // Ford Bronco (first generation)
    {0x96ced66c211414edull, turbo_v6, "aleutian"}, // Ford Expedition
    {0x233129ad7f008ccfull, turbo_v6, "astron"}, // Porsche Macan
    {0x879e06ecbd2569e2ull, turbo_v6, "gresleyxt"}, // figures
    {0x0969e976d376e60bull, turbo_v6, "landstalker2"}, // Lincoln Navigator
    {0xda58f0e6efc40711ull, turbo_v6, "animus"}, // figures
    {0xe72c86983fef4c16ull, turbo_v6, "lowline"}, // figures
    {0xb1aabbe379e6c06bull, diesel_i6, "benson"}, // figures
    {0xddef8843112b2f92ull, diesel_i6, "biff"}, // figures
    {0x813b4b530e463889ull, diesel_i6, "brigade"}, // figures
    {0xa2d98d0bff75babbull, diesel_i6, "hauler"}, // figures
    {0x2e5f37f8732e594full, diesel_i6, "mule"}, // figures
    {0xd9dfb2a33dcc6cd0ull, diesel_i6, "packer"}, // figures
    {0xefa16c1fc306c197ull, diesel_i6, "phantom3"}, // figures
    {0xbd6121ad56729dc4ull, diesel_i6, "stockade"}, // figures
    {0x37bbc46694970469ull, diesel_i6, "wastelander"}, // figures
    {0x449a8943a9da8b26ull, diesel_i6, ""}, // figures
    {0x9f174535f0776a5bull, diesel_i6, "firetruk2"}, // figures
    {0x0bb9fdefc4bde3dbull, diesel_i6, "riot"}, // figures
    {0xdb4399e43a1c19deull, diesel_i6, "bulldozer"}, // figures
    {0xf93024c990fa5beeull, diesel_i6, "crane"}, // figures
    {0xc5d7b9cd1ca9d5deull, diesel_i6, "digger"}, // figures
    {0x14a504b2366c4081ull, diesel_i6, "dump"}, // figures
    {0xa8e5b3b75595f855ull, diesel_i6, "rubble"}, // figures
    {0x81641535832fbd74ull, diesel_i6, "tiptruck"}, // figures
    {0x3e44c05a19e2ebbdull, diesel_i6, "apc"}, // figures
    {0x833f7939ecb6a4e3ull, diesel_i6, "rhino"}, // figures
    {0x4f0a932de35a0e73ull, diesel_i6, "ridgway"}, // figures
    {0xa3ba78a119b73731ull, diesel_i6, ""}, // figures
    {0xeebae6ad3830e800ull, diesel_i6, "airbus"}, // figures
    {0x684a6b97b6b0ac27ull, diesel_i6, "bus2"}, // figures
    {0x04183f18c5bb63b7ull, diesel_i6, "bus2_dmg"}, // figures
    {0x8b94586263ca99c1ull, diesel_i6, "bus2_frag"}, // figures
    {0x49bcb0cd2d5cee43ull, diesel_i6, "coach"}, // figures
    {0x2559ba9e0e35b891ull, diesel_i6, "trotter"}, // figures
    {0x61e7a0a5901b7f5cull, diesel_i6, "ripley"}, // figures
    {0xe335f1738a073febull, diesel_i6, "telehandler"}, // figures
    {0x384976e3228fb145ull, diesel_i6, "tractor2"}, // figures
    {0xef09b242b682b9a9ull, diesel_i6, ""}, // figures
    {0xefbde46d13a6e565ull, diesel_i6, "boxville"}, // figures
    {0x17cbd2686317a450ull, diesel_i6, "taco"}, // figures
    {0x585d8e38d55ed8b4ull, diesel_v8, "iota"}, // figures
    {0x3b0670bea7102573ull, diesel_v8, "ambulance"}, // figures
    {0x4987c27afc041e6dull, diesel_v8, "ambulance2"}, // figures
    {0x5414b212485df7c9ull, diesel_v8, "sandking_4dr"}, // Ford Super Duty
    {0x0bc314db3e5ff14full, diesel_v8, "sandkingxt"}, // figures
    {0x8f3af4a6d6096ae5ull, diesel_v8, ""}, // figures
    {0x4f973e5e23201eb3ull, diesel_v8, "patriot3"}, // figures
    {0x8fdcf2bd589c7ca0ull, diesel_v8, "rentalbus"}, // figures
    {0x3f0d910b190db6fcull, diesel_v8, "towtruck"}, // figures
    {0xcece28cc3ed61d3eull, diesel_v8, "spritz"}, // figures
    {0x94a0ad092c470c9dull, cruiser_twin, "avarus"}, // figures
    {0x0664e3ecef2012c2ull, cruiser_twin, "cliffhanger"}, // figures
    {0xa31effe428b7274cull, cruiser_twin, "nightblade2"}, // figures
    {0xabc6a0af403d7b74ull, cruiser_twin, "zombieb"}, // figures
    {0x9e726dffc8d22decull, cruiser_twin, ""}, // figures
    {0x87b6c9b709dd0b2full, sport_twin, "esskey"}, // figures
    {0x3e6c5cf47eb6609dull, sport_twin, "lectro"}, // figures
    {0x4b82320cc5293143ull, sport_twin, "verus"}, // figures
    {0x736d06980a834213ull, superbike_i4, "carbonrs"}, // figures
    {0xbbe573f0b7da49a8ull, superbike_i4, "double"}, // figures
    {0xc7f646cd87f9a2f4ull, superbike_i4, "fcr"}, // figures
    {0x074c429dde950bc5ull, superbike_i4, ""}, // figures
    {0x303fce14bf767611ull, superbike_i4, ""}, // figures
    {0xc63881012176a9d4ull, single, "enduro"}, // figures
    {0x502184dcceadec47ull, single, "manchez"}, // figures
    {0x10d323d555ac74dbull, single, "sanchez"}, // figures
    {0xa4e829b7e368ef47ull, single, "nimbe"}, // figures
    {0x5cc62112f58b4e42ull, single, "ragno"}, // figures
    {0xf72d33977c9e3bbbull, single, "blazer4"}, // figures
    {0x047f7e807b407545ull, turbo_triple, "outlaw"}, // Can-Am Maverick X3
    {0xfda9bea1d416f987ull, turbo_triple, "blast"}, // figures
    // Electric, or too little to go on.
    {0xf2126b1fe8e6e83cull, no_engine, "raiden"},
    {0xe37cf089bdafe9f0ull, no_engine, "neon"},
    {0x8ea8fc103c513f9aull, no_engine, "eboost"},
    {0x036fe6fd0a3959a0ull, no_engine, ""},
    {0xb59ffda014cf5c1aull, no_engine, ""},
    {0x7859cdc26928ce2dull, no_engine, "caddy"},
    {0xb961de72c18edf77ull, no_engine, "caddy2"},
    {0x3cbd42c50f146e14ull, no_engine, "mobilityscooter"},
};
// no_engine for electric cars and anything that is not in the table.
constexpr EngineId engine_of(uint64_t model) noexcept {
    for (const auto& c : car_engines) if (c.model == model) return c.engine;
    return no_engine;
}
} // namespace motorsport::audio
