# MAME4P

MAME 0.289 for macOS, with emulation improvements for Konami M2, Konami Cobra, Konami NWK-TR, Konami GTI Club, Konami Hornet, Konami GX, SNK Hyper Neo Geo 64, Taito Wolf, Taito F3, Sega System 32, Sega Titan Video, Sega Model 2, IGS PolyGame Master, IGS PGM3, Cruis'n Exotica, The Grid, Midway Quicksilver II and four more games, and some features from other forks.

Build with `./build-mac.sh` (needs `brew install sdl3 sdl3_ttf ccache`). The result is `./mame4p`; its settings file is `mame4p.ini`. The VecBeam documents in `docs/vecbeammame` call that file `vbmame.ini`.

This is Release 1.2. The program calls itself *MAME4P Release 1.2 (0.289-based)*. For netplay, all players need the same release.

`./package-mac.sh folder icon.icns` makes the folder for a release from the finished build: `MAME4P.app`, with SDL and all data files inside, and the licences. Started from the Finder, the application keeps its settings, saves and `roms` folder in `~/Library/Application Support/mame4p`. Started from a command line, it uses the current folder as MAME usually does.

## New in Release 1.2

- **IGS PGM3:** Knights of Valour 3 HD can be played at full speed on an M1, with sound, the intro film and save states. See *IGS PGM3*.
- **Save states:** games with a lot of memory save and load much faster. See *Other features*.
- **Speed:** showing the picture takes less time from the emulation, in full screen most of all. Ordinary games no longer use HDR, which didn't help them; vector games still do. See *Other features*.

## New in Release 1.1

- **Gradius IV:** the music at the beginning of the first stage is no longer drowned in echo. See *Konami Hornet*.
- **Sega Titan Video:** newer emulation from official MAME. Columns '97 has sound. Save states work. See *Sega Titan Video*.
- **Sega Model 2:** save states work, and Dead or Alive's sound is no longer broken. See *Sega Model 2*.
- Save states of Titan Video and Model 2 games from Release 1.0 can't be used. They didn't work there either.

## Konami M2

- Battle Tryst: compressed textures are decoded properly. The character select and VS screens, the camera drone and some clothing were garbled. Written for this fork. The decoder never moved past the start of its data, and stored the result in the wrong byte order.
- The MPEG decoder works. Battle Tryst plays its opening movie, the endings of its 11 characters and its staff film. Without it, the game waits for the opening movie forever: the attract mode stays black, and so would the end of the game. Written for this fork, from the MPEG driver on the game's disc and the MPEG-1 standard.
- Textures in RGB format are drawn properly. The movies need them, and some highlights in Tobe! Polystars and Heat of Eleven '98 are no longer solid white. Written for this fork.
- The Triangle Engine draws on several CPU cores. [TrickoUK]
- Audio DSP and DAC run at the right rate, and the noise burst at power-on is gone. [TrickoUK]
- Faster and more accurate PowerPC recompiler. This includes the official fix for an M2 problem in 0.289. [MAMEdev, TrickoUK]
- Gun games: *Machine Configuration > Screen flash when shooting* can be turned off. The default is the original flash. [based on TrickoUK]
- Battle Tryst has its shadows. The floor marks its pixels with a bit, and a shadow only darkens marked pixels and clears the mark, so that it stays off the fighters and doesn't darken twice. The bit was lost when reading 16-bit pictures, and overwritten before it was used. Written for this fork.
- Tobe! Polystars' music has no more dropouts. MAME's dump of the disc has 28 holes of 0.35 seconds in 11 tracks, one of them 9 seconds into stage 1, where the drive couldn't read it. The emulated drive plays the same bars from another place in the track there. This is a repair, not the original sound; only a better dump can bring that back, and it would be played unchanged. The disc image isn't modified. Written for this fork.
- Evil Night's intro has its night sky. Without perspective correction, the range of the texture coordinates still depended on the distance, so that the sky was one flat colour. Written for this fork.
- Smoothed textures on 3D surfaces are no longer half a texel off, and see-through parts end where at least half of a texel is solid. Pieces of neighbouring textures showed at edges: the square around Evil Night's saw blades, rims around its blood, and frames in Total Vice's railings. The half texel follows from the coordinates that all five games use; the limit of one half was judged by looks and isn't confirmed on hardware. Written for this fork.
- Evil Night's dump has one hole like those in Tobe! Polystars, near the end of disc track 13. It is filled in the same way.
- No loud pop at power-on in all M2 games: the DACs started at their lowest level instead of silence.
- Tobe! Polystars' picture isn't cut off on the right any more, and has no black strip on the left: the game starts it four pixels later than the other games.

### Speed

Measured on an M1 iMac without the frame limiter; 100% is full speed. The first column covers 55 seconds from power-on into play, with the slowest second in brackets. The second was measured during play with `-supersample 2`.

| Game | Speed | Double resolution |
|---|---|---|
| Tobe! Polystars | 534% (309%) | 260% |
| Battle Tryst | 412% (278%) | 166% |
| Heat of Eleven '98 | 318% (232%) | 138% |
| Total Vice | 601% (235%) | 363% |
| Evil Night | 642% (194%) | 366% |

What makes it fast, without any change to pictures or sound:

- Drawing: the pixel code is compiled separately for each drawing mode the games use, hidden pixels are no longer textured and blended, and rows are handed to the other CPU cores without locks. Written for this fork.
- PowerPC: the idle loops of the operating system are skipped, with the same timing. Floating-point status flags are only worked out when a program reads them; this also applies to other games whose PowerPC has a floating-point unit. [the flags are based on TrickoUK]
- Audio DSP: each instruction is decoded once, not every time it runs. Written for this fork.

Some M2 registers started with random values. They now start at zero, so every power-on is the same.

### Additional information:

- Total Vice starts without blood and very quiet. Both are settings, not faults: in the test menu (F2), *Game Options > Violent Mode* is CLEAN, and *Sound Options > Volume* and *Gun Volume* are 4 out of about 30 (player 2's trigger raises them). Evil Night has *Game Options > Blood Color*, which starts as LIGHTNING.
- Start changes the camera during a fight in Battle Tryst (first person, behind, from above). Its sound is mono by default: *Sound Options > Sound Output* in the test menu (F2). In Tobe! Polystars, items flash white, and the picture stands still while the control type is chosen after continuing. All of this is how the games were written.
- Battle Tryst shows the opening movie in the first round of its attract mode and in every fourth one after that. The others have scenes with the characters instead. It also shows only every second picture of its movies, 15 a second. Both are how the game was written.

## Konami Cobra

The board of Fighting Wu-Shu 2nd! (`bujutsu`) and Racing Jam DX (`racjamdx`). Fixes to blending, textures, depth and the links between its processors: [MAMEdev, aderumier]. What follows was written for this fork. Both can be played to the end, and are no longer marked as not working.

### Speed

Measured on an M1 iMac without the frame limiter, window or sound output, from power-on into play, in steps of two seconds. The figures are approximate. In a window with sound, it was 179% in a fight and 201% in a race.

| | Speed |
|---|---|
| Fighting Wu-Shu 2nd!, average (slowest) | 314% (146%) |
| Fights | 219 to 244% |
| Racing Jam DX, average (slowest) | 436% (174%) |
| Races | 174 to 273% |

- The games also run at the right speed now. The board shows at most one new picture per refresh, but the emulated one accepted any number of them. The countdown on Fighting Wu-Shu's character select ran about six times too fast, and its title screen was drawn 28 times per refresh.
- In fights, 8 to 23% of the refreshes had no new picture, which looks like slow motion. The graphics processor was too slow, as MAME counts one cycle per instruction where a real PowerPC 604 can do several at once. It now runs 1.5 times as fast, and each refresh has its picture.
- Pictures are drawn in the background by the other CPU cores. Waiting loops are skipped, and nearly all of the memory is accessed directly.
- The other cores start on a picture before all of it is there, which makes races 20 to 30% faster.

### Timing and coins

- The screen refreshes 55.7 times a second, not 60, so both games ran almost 8% too fast. The start-up program of the graphics board sets 640 by 449 pixels in all. In a video of a real Fighting Wu-Shu 2nd!, the texts blink at the speed that follows from this, and Racing Jam DX's own clock counts 1/56 of a second for each refresh.
- Fighting Wu-Shu 2nd! waits for the screen before each step of the game. Old patches had taken this out, and MAME reported every picture as finished at the next refresh, ready or not. So the game could run ahead of the screen: the camera flight at the start of a demonstration fight took half as long as it should, and about five pictures were missing at the start of a real one. The timing now matches the video.
- Fighting Wu-Shu 2nd! uses up its credits. The input board didn't know the command for taking coins off, so one coin was enough for any number of games. NBA Play By Play has the same input board, but wasn't tested.
- *Sound DRAM Check* in Fighting Wu-Shu 2nd!'s test menu doesn't hang any more. The sound board could get a message a moment before it was sent, and its answer was then missed.

### Racing Jam DX's controls, clock and start

- *Start* also changes the view during a race: from behind the car to the driver's view and back. The game's test menu calls it "view shift", too, and knows no other button.
- Manual transmission can be played now. X shifts up and Z shifts down (the right and left shoulder buttons of a gamepad), and the car stays in gear. The gear lever used to be on the same keys and stick as the steering wheel: steering left in 3rd gear changed to 1st. It is now on the right stick, or on I, K, J and L, for those who have an H-pattern shifter. In the test menu, the up and down arrow keys still work. The game doesn't need the clutch.
- The clock in *Bookkeeping* is right. The game doesn't accept years before 97, so in 2026 it went back to December 11, 1997, 21:00 at each start. It gets a year with the same days of the week now, which is 1998.
- Five of the patches that MAME needed to run the game are gone. The graphics board draws its 122 test pictures at the start again (small numbers count up meanwhile). MAME left them out, so the main board loaded its files too early, and a queue for disk requests ran over. That was behind one of the patches. The result of the test is still ignored, as the pictures aren't the same to the last bit.

### Graphics

The drawing follows the chip's registers. Their meanings come from the games' own graphics programs, which still have a list of test modes with names.

- Shadows are see-through, stay on the floor instead of covering the fighters, and don't get darker where they overlap: the stencil buffer and the transparency of textured polygons were missing.
- No more black lines under or beside text, icons and other pieces: textures were read half a texel off, and always wrapped around at their edges.
- The sun in the sunset stage doesn't flash in strips any more. It is drawn at exactly the same distance as the sky, so the depth of a flat surface has to be exact.
- Distant scenery fades into haze, and hit sparks, boxes and reflections have their real strength.
- Rain was solid white and only in every other picture. It is faint and drawn in all of them.
- There are two picture buffers and a depth buffer that is never cleared, as on the board.
- Racing Jam DX's mirror shows a mirrored view of the right size, and its picture has 384 lines, without the strip of noise at the bottom. Both games read the width of the screen from the chip, and got 0.

This was checked against what the games ask for in all 12 stages of Fighting Wu-Shu and in races, not against a real machine.

### Sound

- The DSP that mixes music and effects is emulated, with the four instructions that MAME was missing. It passes the board's own test. Music used to start about a second late, lose about 1,100 samples each second and ignore its volume. It now matches the recording on the disk, and fades.
- Racing Jam DX has a second pair of speakers for music. During a race, the music only comes from these, so there was none without them. On stereo speakers, MAME mixes both pairs.
- The volume settings in the test menus work, and so does Racing Jam DX's balance between SE (effects) and BGM (music).
- The synthesiser has the volume, pan and effect scales that the games were written for, smoother samples, a low-pass filter, chorus and reverb.

There is no documentation for the synthesiser (Ricoh RF5C400). The strength of its filter comes from a recording of the NWK-TR board, which has the same chip. Its reverb, and how notes start and fade out, come from one of the Hornet board (see *Konami Hornet* below). The speed of the chorus is still an estimate, and so is the volume of the effects compared to the music. The Spatializer 3D stereo effect of Racing Jam DX's cabinet is missing: it was only measured on the NWK-TR board. Apart from the NWK-TR and Hornet games, other games with this chip sound as before.

### Additional information:

- Save states work, also after closing the program.
- In fights, Button 1 is punch, 2 is kick and 4 is guard. Button 4 also confirms letters in the name entry, and is "SHOT1" in the test menu. The original cabinet had three buttons: guard, punch and kick.
- 55.7 pictures a second don't fit a 60 Hz screen evenly: about four of them each second are shown twice.
- The emulated hard disk is faster than the real one. In the video, the logo before a demonstration fight stays about three seconds longer.
- Racing Jam DX needs setting up once, as the cabinet did after its battery ran out. At "OPTION SETTINGS BACKUP DATA ERROR" press the test switch (F2), and again at "RECORD BACKUP DATA ERROR". In the menu, press the up arrow once to get to *Game Mode*, and then Start (1).
- Racing Jam DX takes 3 coins for a game by default. *Coin Options* in its test menu (F2) changes that. It only saves records if *Course Record Saving* in *Game Options* is on. It is off by default.
- Racing Jam DX needs about 80 seconds to start. For half a minute of that, it turns the steering wheel to both ends three times, as the cabinet does. F10 turns the speed limit off, and on again.
- While Racing Jam DX loads sounds, it doesn't look at the coin switch, as on the board. A coin at a black screen between two demonstrations can get lost.

## Konami NWK-TR (Thrill Drive, Racing Jam)

The board of Thrill Drive (`thrilld`), Racing Jam (`racingj`) and Racing Jam: Chapter II (`racingj2`). All three can be played to the end, and are no longer marked as not working. Only the older sets of Thrill Drive (`thrilldb` and those like it) still are, as they weren't available. What follows was written for this fork.

- The two SHARC DSPs, which took three quarters of the time, use MAME's recompiler instead of the interpreter. It drew garbage or crashed on this board, because of how it did DMA: copies now start right away, only the end of a chain raises the interrupt, and a copy can't overtake the program's last write. The wrap-around of circular buffers is fixed as well, in both the recompiler and the interpreter.
- Rear view mirrors and Racing Jam's car previews work. With the Y axis starting at the bottom, the Voodoo clipped triangles on the wrong side of the screen.
- The 2D layer was 4 pixels too far left, so that the mirrors and previews didn't fit their frames, and Racing Jam's menus had a black strip on the right.
- Thrill Drive's vehicle select ran at 15 pictures a second instead of about 29: checking the Voodoo's status cost the DSP far too much time.
- Text, maps and other 2D graphics don't jump any more when the picture is swapped in the middle of the screen, as when loading a course.

### Controls, clock and self-test

- **Thrill Drive's Japan and Europe courses can be chosen.** The chip that reads the wheel and the pedals (ADC12138) was emulated with half of its range. The wheel got to 60% at most, and the course menu needs 61% to leave the USA. The car steers as far as it should now, too. The arrow keys turn the wheel as fast as in MAME, but further if they are held.
- Manual transmission can be played. X shifts up and Z shifts down (the right and left shoulder buttons of a gamepad). The gear lever used to be on the same keys and stick as the wheel, and the wrong way round: on this board, pulling the lever shifts up. In the test menu, the up and down arrow keys still work.
- The sets for cabinets with an H-pattern lever and a clutch (`racingjn`, `racingj2n`, `thrilldja` and those like them) have the lever on the right stick, or on I, K, J and L. X and Z move it from gear to gear.
- *Start* also changes the view during a race.
- The clock in *Bookkeeping* is right in both Racing Jam games. As in Racing Jam DX, they don't accept years before 97, and went back to December 11, 1997, 21:00 at each start.
- All three games pass their complete power-on self-test, with the DIP switch *Skip Post* off. Both Racing Jam games used to stop there: the memory of the network board could not be read back, a page of the test was on the graphics board that wasn't shown, and the test of the picture memory wrote in front of it.

### Picture

- The picture has 384 lines, and no black strip above it. The test menu's screen check and a recording of a real board show the same.
- 55.2 refreshes a second instead of 55.6. That is what the chips are set to, and the speed of a lap clock in the recording.
- Racing Jam's two graphics boards take turns with the pictures. Each has its own 2D chip now, and gets its own copy of the texts and colors.

### Sound

- These games have the same synthesiser program as the Cobra games, so they use the same model of the chip now: its scales for volume, pan and effects, the low-pass filter, chorus and reverb are ignored in MAME.
- The Spatializer 3D stereo chip of both Racing Jam games is emulated, as a filter for the difference between left and right.
- Filter, reverb and Spatializer were adjusted to [a recording of a real board](https://www.youtube.com/watch?v=f9YtR_t9VMQ) with Chapter II. In a race, the levels from 55 Hz to 8 kHz are within about 1.3 dB of it, for the sum and for the difference of both channels, apart from the bass and treble that the recording lacks (see below).
- What isn't certain: Thrill Drive has no Spatializer here, because it doesn't show the logo; there was no recording of it to compare with. The recording gets quieter below 200 Hz (by 6 dB at 60 Hz) and above 4 kHz (by 3 to 4 dB). This was left out, as it may come from the recorder. The speed of the chorus is still an estimate.
- The reverb is built like the real chip's, and notes start and fade out as they do on a real board (see *Konami Hornet* below).
- Racing Jam itself plays more quietly than Chapter II. It gets more gain, so that all three games are about equally loud.

### Speed

Measured on an M1 iMac without the frame limiter, window or sound output, from power-on into a race, in steps of two seconds. The figures are approximate.

| | Speed |
|---|---|
| Thrill Drive, average (slowest) | 486% (295%) |
| Racing Jam, average (slowest) | 483% (252%) |
| Racing Jam: Chapter II, average (slowest) | 442% (217%) |

In a window with sound, Thrill Drive's race runs at a steady 100% (210% without the limiter), and Chapter II's as well (176%).

The drawing commands of the recompiler and the interpreter were the same for the pictures that show the same moment, in all three games. 36,000 random pieces of DSP code gave the same results in both. A replay after loading a state can drift from the original run.

### Additional information:

- Each game needs setting up once. Thrill Drive: press the test switch (F2) at the backup data errors. Racing Jam and Chapter II: press F2 at each of the two errors.
- Both Racing Jam games only keep new records after a restart if *Course Record Saving* in *Game Options* is on. It is off by default. The rankings go by the total time of all laps.
- In Thrill Drive's storms, the lightning makes the sky white in one picture and the scenery in the next. That is how the game does it.
- Loading a state right after starting the program is safe, even if a DSP was in the middle of a loop when the state was saved. The same goes for all games whose SHARC DSPs use the recompiler.
- **Linked cabinets.** Copies of MAME can be connected by network, for races against each other in Thrill Drive (up to four), Racing Jam and Chapter II. MAME's network board only answered the self-test; how it works was worked out from the games' programs and is written down in `konami_gn676_lan.cpp`.
  - Every cabinet needs its own *Network ID* first: test menu (F2), *Network Options*, change it with Start (1), then *Save and Exit*. Thrill Drive shows there who is connected.
  - Two computers: `mame4p thrilld -comm_remotehost <address of the other one>` on both. With more, put all addresses in the list, separated by commas.
  - One computer: every copy needs its own port, `-nvram_directory` and `-cfg_directory`, for example `-comm_localport 15120 -comm_remotehost localhost:15121` and `-comm_localport 15121 -comm_remotehost localhost:15120`.
  - All need the same game. Lost packets aren't sent again, as the games expect some to get lost, and the copies don't wait for each other. After two seconds of silence a cabinet counts as disconnected.
  - Tested on one Mac: Thrill Drive with two copies for 95 seconds of a race and with three for the start, both Racing Jams with two for the start. Not tested: real computers apart, Wi-Fi, the finish of a race, four cabinets, Racing Jam with more than two, loading states while linked. A firewall such as LuLu has to allow `mame4p`. There is no protection: only use it in a network you trust.

## Konami GTI Club (GTI Club, Solar Assault, Operation Thunder Hurricane, Hang Pilot)

What follows was written for this fork.

- GTI Club starts without *DEVICE ERROR (STEERING WHEEL)*. At every start, the game has the motor turn the steering wheel to the right, left and right, a little stronger every second, and checks that it moves. The motor wasn't emulated. Now the wheel follows it, but only during this check and only if it is near the middle; after that, it is the player's. The countdown from 50 is the game's own. A wheel that moves from strength 4 on is an assumption: it is the value the game itself uses for a wheel that failed the check.
- Operation Thunder Hurricane (`thunderh`) is played with two guns: mouse or lightgun, and the right mouse button throws bombs. It is no longer marked as not working. Its gun board (GN680) runs its own program now. Each gun has a camera that looks at two infrared lights at the cabinet, and the board works out from their picture where the gun points. MAME draws that picture for the place where the mouse is, and the two boards talk to each other through their network chips. The cameras have few lines, so MAME chooses the player's distance from the lights, within 10 percent, so that the result fits the mouse best: in 506 measured points it was off by one pixel at most nine times out of ten, and by four at worst.
- Save states of GTI Club, Solar Assault, Operation Thunder Hurricane, Winding Heat, Midnight Run and Jet Wave contain whether the 3D picture is on, and text and backgrounds are drawn anew after loading. In a newly started program, a state of Solar Assault gave garbled characters and no 3D. The drawing fix also applies to Konami NWK-TR and Cobra.

### Additional information:

- Solar Assault stops at *24G BAD* until its settings are initialised: hold the test switch (F2) while starting the game, until *EEPROM INITIALIZE COMPLETE* shows, release it, and restart the game if the check then stops at *22M BAD*.
- Operation Thunder Hurricane shows no cursor, only the shots, which scatter by about 10 pixels around the aim. That is how the game was written. The exact aim is in the test menu (F2), *GUN SETTINGS*. It follows the mouse after about 8 pictures (0.13 seconds): the board looks at two pictures of the camera at a time and averages, and the game takes its time, too. With *DIP Switches > Controls: Joystick*, it is played with a joystick.
- Not known about its gun board, and guessed: how long an exchange between the boards takes (0.5 ms), and how often its lamps are updated.

### Hang Pilot's speed

Measured in flight on an M1 iMac without the frame limiter, window or sound output, for about 50 seconds of each course. In brackets, the slowest two seconds. Easy and Hard were measured without the background layer.

| Course | Speed |
|---|---|
| Easy | 262% (211%) |
| Medium | 228% (167%) |
| Hard | 262% (204%) |

- The two SHARC DSPs use the recompiler. With it, the game used to stop at a white screen: the program switches on DMA first, waits for room in the Voodoo's FIFO, and then writes the address of the list to copy. On the real chip, writing the address starts the copy, and an address of 0 means that there is none. MAME started it a fixed time after switching on, with whatever address was there.
- This also applies to the NWK-TR and Hornet games, whose DSPs work in the same way.
- The 19 drawing modes that the game uses of the 3dfx chips are compiled separately, like those of other games. This changes no picture.

### Hang Pilot's backgrounds

MAME never showed the game's background layer, so everything behind the 3D picture was white: the sky of the Medium course, which is a night flight, and the menus. Written for this fork.

- Where the 3D picture is pure white, the background shows: clouds and the moon in the Medium course, a landscape behind the gliders in the pilot selection, a metal floor and a blue sky in the course selection and the instructions, and the test grid of the service mode. The Konami logo turns in front of black, before the background fades to white.
- The sky of the Easy and Hard courses stays plain. There are panoramas for them as well, but the game covers them with a plain colour.
- The warning at the start is on both screens. The game sends its characters to both graphics boards at once, but only the first one got them.
- Text and backgrounds are 4 pixels further to the right, so that the test grid fits the screen exactly.

This follows from three films of real machines: YouTube 6PjPfJRFFn4 (start-up, Easy), 1fvN2q468OU (instructions, Easy, at the AOU show in 1997) and QCb-bnn0RTg (Easy and Hard, at the ASI show in 1997). None of them shows the Medium course or the end of the pilot and course selection. There, the picture on the lower screen gets brighter and then breaks up into black, because it reaches pure white. That follows from the same rule, but isn't confirmed.

### The 3D chip

Faults in the drawing of Konami's 3D chips K001005 and K001006, which GTI Club, Solar Assault, Operation Thunder Hurricane, Winding Heat, Midnight Run and Jet Wave use. Written for this fork.

- **Depth and fog follow the perspective.** MAME spread the distance evenly over each polygon, which puts the middle of a long polygon, such as a road, too far away. Things behind or below it showed through, and the fog there was too thick: at the end of Winding Heat's intro, white fog covered the whole road, a block below the road showed through it in the ranking, and a piece of wall was missing next to the stairs in GTI Club's demo. In a film of a real Winding Heat, the fog leaves the road clear.
- **Cut-out textures have hard edges** where the game filters textures (Solar Assault, Operation Thunder Hurricane). MAME let the right and lower edges of explosions, trees and the like fade to black. Where a neighbour of a pixel is transparent, the chip takes the one next to it along the texture's second axis. Solar Assault's demo shows the same explosion right in front of the camera as the film (at 4:16), and the two agree cell by cell.
- **No light lines between ground tiles** in Operation Thunder Hurricane. MAME looked up textures with an offset of almost half a pixel, and at the edge of a tile that reached the opposite side. The coordinates in the games fit a chip without an offset.

- **The player's car has its shadow in Winding Heat's races**, as on the real machine. The game draws it with a command of the chip that is mostly used only to mark the end of a block (0x80000000: no texture, no depth check). MAME always took it for that mark and threw the shadow away.

Not faults, although they look like it: the thin cracks in Solar Assault's Konami logo while it flutters, single black dots between the ground tiles of Operation Thunder Hurricane (corners in the game's own data are 1/16 pixel apart), the flicker of explosions in Solar Assault, which the game only draws in every other picture, also on the real board, and the blocky textures of GTI Club and Winding Heat, which never switch the filter on.

The films: YouTube mzR7B9fAUHs (Solar Assault on a real board, 4K), sThS9iUeyGM (a Winding Heat machine, intro) and uKQ8Q1OBx0Q (Winding Heat, a race).

## Konami Hornet (Gradius IV, Silent Scope)

The board of Gradius IV: Fukkatsu (`gradius4`), NBA Play By Play (`nbapbp`), Teraburst (`terabrst`), Silent Scope (`sscope`) and Silent Scope 2 (`sscope2`). All five can be played, and none of these sets is marked as not working any more. What follows was written for this fork, unless it says otherwise.

- **Silent Scope 1 and 2: the text on the screen no longer has black boxes around it**. The 2D chip (Konami 037122) can mix its layer with the 3D picture, by a weight that comes with each color. MAME ignored that and drew everything solid. The programs of both games contain the table that shows what the weights mean. Letters have smooth edges now, and the boxes behind messages are see-through. NBA Play By Play uses the same for its score panels.
- **The scope of both Silent Scope games is twice as smooth**. It showed 13 to 15 new pictures a second and now shows 29, one for each step of the game. The board of the scope has no interrupt of its own. The 2D chip (Konami 037122) of the main board has one every eight lines, and there the program looks at the line counter of the scope's board to catch the right moment. MAME had one interrupt for each picture instead, and a line counter that never moved.
- **Silent Scope: the marker on the map no longer loses a half**. The recompiler of the DSP started each transfer to the graphics chip a little too late. The settings for the next texture could overtake the last triangle of a picture, in either game.
- **Silent Scope 2: the covers of the air ducts in the laboratory no longer flicker**. They lie exactly in the ceiling. The program rounds the position of each object, so a cover was up to 14 of 65,536 depth steps in front of the ceiling or behind it, changing with every picture. This is the game's own doing as far as the numbers show, so the real board may flicker, too; no recording of that place was found. In these two games, a see-through surface that lies up to 16 steps behind another one is drawn now.
- Silent Scope 2's thermal view has fine noise instead of stripes. The graphics chip's rotating stipple pattern goes on from pixel to pixel, as its manual says. MAME started it again on every line.
- The first start needs no setup. The games used to stop with "backup data error" or similar, and wanted a visit to the test menu. They now find the settings that they write themselves when nothing is changed there.
- 58.05 refreshes a second instead of 58.41. That is what the chips are set to. The sound of [a recording of a real board](https://www.youtube.com/watch?v=kNBDHm7U3go) with Gradius IV stays within a hundredth of a second of it for 40 seconds.
- The 2D layer was one pixel too far left.
- MAME's bug tracker has two crashes of Gradius IV. The one [in the self-test at 15 kHz](https://mametesters.org/view.php?id=8523) (DIP switch *Monitor Type*) is fixed, for NBA Play By Play too: part of the picture was drawn outside of the picture memory. The one [at the boss of stage 6](https://mametesters.org/view.php?id=8423) never happened here in 36 fights, so it isn't certain that it is gone. MAME stopped there because of a read from a register that it didn't know. It goes on now.
- Gradius IV and NBA Play By Play show their self-test on black, as on the board. Leftovers in the picture memory were visible behind it.
- Silent Scope's DSPs use the recompiler, like those of the other games, which makes it more than twice as fast. It also passes its complete self-test, which used to crash MAME.
- Silent Scope 2 has all of its textures. The map of Britain, the picture of the cabinet and the training target were missing or torn: the game loads wide textures in pieces, in the order in which the real graphics chip stores them.
- Silent Scope 2 aims where the pointer is. Its settings came from a cabinet, and were up to 60 pixels off.
- Teraburst starts with its complete self-test, too ("GUN I/F ERROR" before), and its cursors are exactly where the mouse or lightgun points. They were up to 25 pixels off.

### Sound

- These games have the same synthesiser program as the Cobra and NWK-TR games, so they use the same model of the chip now: its scales for volume, pan and effects, the low-pass filter, chorus and reverb are ignored in MAME.
- **The reverb is built like the real chip's.** In the recording, the difference of the two channels answers the sum of both with a pattern of echoes. It comes apart into a delay, two all-pass filters and four feedback loops, with one tap for either channel. Without them, only noise is left. MAME has no reverb here.
- The chorus is added to the right channel and subtracted from the left one. Notes start and fade out exponentially, with the speed that was measured. The filter has its resonance, which Gradius IV uses in the music of its demo.
- In the first minute of Gradius IV (a jingle, the title music and the demo), both the sum and the difference of the two channels are within 1 to 2.5 dB of the recording on average, in eight parts of the spectrum and in steps of a few tenths of a second. The treble used to be up to 20 dB too strong, and there was hardly any stereo effect.
- The chorus makes a few echoes of its own, with a constant level, and one setting (register 0x27) sends the chorus into the reverb. Release 1.0 took that setting for the level of the echoes. Gradius IV turns it up almost eightfold in the opening of the first stage, where the echoes then were louder than the music. Checked with [a recording of an arcade machine](https://www.youtube.com/watch?v=q-zEAYRuWlg): the echoes now have the strength they have there (0.03 of the chorus, 0.52 in Release 1.0).
- What isn't certain: the echoes were only measured for two of the six reverb types, *Room* and *Hall 1*. The others only differ in one register, which was the length of the delay for these two. The speed of the chorus is an estimate.

### Speed

Measured on an M1 iMac without the frame limiter, window or sound output, from power-on into play.

| Game | Speed |
|---|---|
| Gradius IV, stage 4 | 379% |
| NBA Play By Play | 376% |
| Teraburst | 379% |
| Silent Scope | 429% |
| Silent Scope 2 | 509% |

With the scope held all the time, Silent Scope runs at 448% and Silent Scope 2 at 498%.

### Additional information:

- Silent Scope and Silent Scope 2: aim with a mouse or lightgun, and hold *View Scope* (Left Alt or the right mouse button) to see the scope as a lens over the main screen. *Machine Configuration > Scope View* changes when it is shown. [aderumier] The red circle on the main screen sways around the point that you aim at. The games do that.
- Silent Scope can also run on the board with the newer graphics chips, and Silent Scope 2 on the older one: `sscopevd2` and `sscope2vd1`. They need no other files.
- Not faults: black edges around the crystal in Gradius IV's opening, and "JVS NOT FOUND" in its self-test. The real board shows both.
- Both Silent Scope games show "Now Loading" for several seconds when they start. They only load graphics between two pictures, which MAME doesn't time. This wasn't compared with a real board.
- Silent Scope 2 has black lines that belong to the game: under the name at the red circle (it changes between red and black), around the branches of the big fir tree at the start of the Norway mission, and as straps on the soldiers. A direct recording of a real board shows the same ones.
- The surfaces in Silent Scope 2's thermal view change their brightness at random, and quick turns leave a ghost of the picture before. The game does both.
- Teraburst's gun cameras are only imitated: MAME answers for the board that reads them.
- Thrill Drive's version for this board (`thrilldgeu` and those like it) wasn't available. It is still marked as not working, and untested.

## Konami GX

The board of Gokujou Parodius (`gokuparo`), TwinBee Yahhoo! (`tbyahhoo`), Sexy Parodius (`sexyparo`), Salamander 2 (`salmndr2`), Lethal Enforcers II (`le2`) and others. What follows was written for this fork.

- **Sprites no longer flicker or run ahead of the scenery.** At the start of each blanking period, the sprite chip copies the list of sprites and draws the next picture from its copy. The games rely on that and start on the next list right away. MAME drew from the list itself, often half rewritten.
  - Lethal Enforcers II: the stagecoach, riders and bystanders vanished or flickered.
  - Gokujou Parodius and Sexy Parodius: objects on the ground were one picture ahead of it and jittered by a pixel. Now they move exactly with it.
  - In Taisen Puzzle-dama, four out of five pictures came from a half-written list, in Racin' Force one out of eight. In Racin' Force, the road now waits for the copy as well, so that cars and trees stay in their places on it.
- **Reverb, echo and the balance between music, effects and voices follow the games' settings.** Each voice has two levels, one for the reverb and one for the echo, and belongs to one of four volume groups. MAME ignored that and sent every voice to both effects at the same level. What the registers mean was worked out from the games' own sound programs. Two numbers are guesses: how much one step of the effect levels is (8 steps of the normal volume), and the overall gain of 1.5, which keeps the games about as loud as in MAME. The hand-made volume corrections for Tokimeki Memorial Taisen Puzzle-dama and Dragoon Might are gone, because the groups do their job.
- Shadows and highlights have their exact colours, and the faintest ones are drawn too. They are worked out for each pixel, so overlapping ones no longer add up. In Lethal Enforcers II, the red flash when you are hit no longer tints the text, the ammunition display and the bullet holes.
- See-through sprites no longer miss their last colour, for example the splash of the waterfall in Sexy Parodius.
- A dimmed background layer no longer dims the sprites and the back colour. This makes no visible difference in the five games above.
- *Mask ROM Check* in the test menu (F2) says OK for all chips of the five games. It called good chips BAD, because their data was read back in the wrong order and without the bank registers. This also corrects the background chips of Tokimeki Memorial Taisen Puzzle-dama, Soccer Superstars, Versus Net Soccer and Winning Spike.
- Save states of the games with two screens (Run and Gun 2, Soccer Superstars, Versus Net Soccer) go on exactly where they were. The driver didn't save which of the two pictures was being drawn, so the first picture after loading was an old one.

One function of the sound chip is still missing: registers 6 and 7 of each voice belong to it, but what it does isn't known. In Soccer Superstars and Versus Net Soccer, the ROM check still calls some chips of the playing field and the sound BAD.

The first four games were watched through all of their stages, played by script with invincibility, and Lethal Enforcers II through the bank and saloon stages and its demos. Games for two players and the versions for other regions are untested, and there was no real board to compare with, neither for the pictures nor for the sound.

### Golfing Greats 2

Golfing Greats 2 was sold outside Japan as Konami's Open Golf Championship. The sets are `opengolf` and, for Japan, `ggreats2`.

- **The ground no longer flickers or breaks up.** The game draws each picture of the course in two halves, the near ground and then the far ground, and shows it only when both are done. MAME drew straight from the tables the game was still changing. So the ground ran one picture ahead of the golfer, trees and flag, and at each change of camera striped green walls stood in the way for a moment.
- Rivers and lakes no longer leave grey or dark streaks down to the bottom of the screen.
- Golfer, trees, flag and display are 16 pixels further right, where they belong: the flag stands in its hole and labels fit their frames. The picture is centred on the screen.
- Save states work when loaded after a fresh start. Before, the game stood still, because loading cleared the line counter of the timing chip (`k053252.cpp`).

To hit the ball, **hold** the shot button until the power is right and let go. Press it again when the marker reaches *NICE*. Left and right set the direction.

When the game loads a new part of the course, one picture is made from the new map and the old tables. MAME4P keeps the last good picture instead of showing it. Whether the real board shows it isn't known.

Hole 1 of all four courses was played by script, one hole to the end. The other holes, games with several players and `ggreats2` with its shot lever are untested, and there was no real machine to compare with. MAME still marks the game as not working.

## Hyper Neo Geo 64

- 3D windows are drawn at the right scale and clipped. The letterboxed shots in Fatal Fury Wild Ambition's intro are no longer stretched. This should also fix Buriki One's how-to-play screen. [QuietClubGames]
- 3D and tilemap fades use the register the game picks. [QuietClubGames]
- Sound: silenced voices no longer play along with new ones, finished voices are freed, and samples are interpolated more smoothly. [QuietClubGames, MAMEdev]
- Changes made in MAME after 0.289: tunnel mist and camera handling in Xtreme Rally, 3D palette selection, and the network CPU of the racing games. [MAMEdev]

## IGS PolyGame Master

### Sound

The changes are in `ics2115.cpp`, so Virtua Bowling and Fearless Pinocchio have them too. How the chip behaves was measured on real boards by others: [PGMTech](https://github.com/laoo/PGMTech) and the [PGM core for MiSTer](https://github.com/MiSTer-devel/Arcade-IGSPGM_MiSTer) by Martin Donlon. The code was written for this fork.

- Samples are read as 8 bits. They were read as 16 bits, which added a harsh treble to nearly every sound. [the cause was found by the MiSTer core's author and fixed in MAME after 0.289]
- Knights of Valour, Knights of Valour Plus, Photo Y2K and Dragon World 3 no longer cut sounds off. The end of a fade was reported as a timer interrupt, and a timer that the games never start ran at more than 200,000 ticks per second, so the sound processor kept answering interrupts until the next beat, up to 20,000 times per second. In 48 seconds of Knights of Valour, 51 of 493 sounds were cut short, now 4 of 522.
- Fades have the measured speed. Official MAME went back to an older guess, because the measured speed cut off the title speech of Knights of Valour (MT 09541). The interrupts above were the reason. The start and end of a fade are no longer ignored.
- A sound that ends is reported at once, not up to 16 ms later.
- The pan position follows the measured table. Sounds are about 2 dB quieter for that reason.
- The sum of all voices isn't limited to the level of one voice, unlike in the MiSTer core. A recording of a real board has peaks 12 to 17 dB above the average level, which that limit would not allow.

### Knights of Valour and Knights of Valour Plus

- Three commands of the protection chip do what the games expect: add two values, count up, count down. The chip also answers with its signature. In Knights of Valour Plus, two rooms can be left again and the fire sword can be picked up (MT 00958). [Pasky, official MAME, December 2026; checked against the games' program for this fork]

### Flash 3-in-1 and Photo Y2K 2

- The program ROM of Flash 3-in-1 (`pgm3in1`) is decrypted correctly. One data bit was wrong in a quarter of the words of the second megabyte, which holds the data of the spot the difference game and part of the sound program. That caused the wrong blocks and the scrambled photos. [FinalBurn Neo has the right condition as well; checked against all 9,900 differences of the 825 photos, which now fit their photo]
- The protection chip answers all commands of the game. All four entries of the selection can be chosen, cards are dealt to their places, and the hands show the right cards. The chip isn't dumped. The answers come from other programs by IGS: the dumped chip of Photo Y2K, and Happy 6-in-1, which has the same card games. FinalBurn Neo's list of commands was used to find out what to look for.
- The time limits of the spot the difference game are those of Photo Y2K's chip, in Photo Y2K 2 as well (for example 38 instead of 35 seconds in stage 8, 30 instead of 17 in stage 12).
- Text and background pieces that are placed by the chip are no longer drawn in the first column, in Photo Y2K 2 as well.
- Not certain: the places of the four games on the selection screen (command 40) are FinalBurn Neo's, no original was found. The countdown is partly covered by the game on the right. Some places on the card tables could differ by a few pixels, as Happy 6-in-1 is another game. The older set `pgm3in1c100` wasn't available for a test.

### Additional information:

- Not done: the timing of the sprite DMA and of interrupt 4, which MAME has changed since 0.289. White noise, which no game was seen to use.

## IGS PGM3 (Knights of Valour 3 HD)

This is new in Release 1.2. MAME 0.289 only has a skeleton of this board, with a black picture. Official MAME got a working driver in November 2026, by Peter Wilhelmsen and others, which this work is based on. Its author gave a speed of 4 to 10%.

The board is a small Linux computer: an ARM1176 processor with 2 GB of memory, a Mali-200 graphics chip, and a chip for H.264 films. The game is on an SD card.

### What was taken over

The driver `pgm3.cpp` with the parts of the IGS38 chip (`igs38_*.hxx`), the graphics chip (`mali200`), the film chip (`hantro_g1`), the DMA controller (`pl080`), the clock (`s35390a`), the HDMI transmitter (`cat6613`), corrections to the interrupt controller (`vic_pl192`), and the ARM11 processor with its recompiler. [Peter Wilhelmsen, R. Belmont, David Haywood and others, official MAME]

- The processor is a device of its own here: `src/devices/cpu/arm11`. Official MAME changed the ARM7 code for it, which hundreds of other games use. In this fork, those games keep the code that they had.
- The set needs the two ROMs, the card image, and `iomcu.key`, the 16-byte key of the controls' processor (CRC 736d4d54). `fram_clear.bin`, the settings memory of a real board, isn't needed: an empty one gets what the game's own *System Reset* writes, with the factory rankings.

### Speed

On the M1 iMac, without a window:

| | |
| --- | --- |
| Start-up and loading, 64 seconds | 102% on average, slowest second 24% |
| Intro film | 186% |
| Demo, 150 seconds with several fights | 218% on average, slowest second 144% |
| Play in stage 1 | about 215% |

In full screen with sound, on a 4.5K display, a demo fight reaches 157%. From a cold start at normal speed, the sound had 3 short breaks in 69 seconds of demo, menus and play, and about 5 while the intro film starts. The first two seconds after loading a state stutter, as the whole program is translated anew.

- **Graphics.** All processor cores draw, each one tile after the other, and the game's program goes on in the meantime. Shaders are translated into operations on whole tiles, the part of a texture that a tile needs is read once, and a sprite's palette once per picture. One core needs 5 to 8 ns per pixel, with Apple's vector instructions. The pictures are those of the official code, to the last bit.
- **Recompiler.** Translated addresses are kept until the game's Linux discards them, loads and stores take the short way in nearly all cases, and floating-point and media instructions no longer end a piece of code. Code at an address that another program had used before was translated up to 68,000 times per second in some moments; that is fixed.
- **Waiting.** The game keeps asking Linux for the time until the next picture is due. Each of these questions now takes the 10 µs that a real processor needs for it.
- **Film.** macOS decodes the intro. Official MAME needs Cisco's OpenH264 library for it, which has to be installed separately.
- **Lists.** The drawing lists are read by the drawing threads as well, which have the same priority as the emulation.
- **Card.** Data from the card is decrypted with tables and moved in words.

### Additional information:

- The processor runs at 944 MHz, the clock that Linux works out from the board's registers, and instructions take the time in ARM's documents. Memory has no waiting time. The graphics chip draws one pixel per clock (200 MHz), but never longer than 4 ms per picture. With this, fights have 50 new pictures per second. There was no recording of a real board to compare it with, so that number could be different.
- Two faults of the official processor code are fixed: signed 16-bit loads from odd addresses, and loads and stores with user rights (`LDRT`, `STRT`) in the recompiler.
- A state has about 700 MB, as it holds the memory of the board. Saving takes 2.6 seconds and loading 1.2 (see *Other features*).
- The DIP switch for 800x600 only changes the picture while Linux starts. The game goes back to 1280x720 by itself.
- Not tested: controls connected by JVS, the four older versions (`kov3hd101` to `kov3hd104`), and Intel Macs, where the drawing has to do without the vector instructions (the code for that was tested on the M1).

## Taito Wolf (Psychic Force 2012)

A Pentium MMX PC with a 3dfx Voodoo and a sound board by Taito (`pf2012`). In MAME it has no sound and runs at about a sixth of full speed. Here it can be played to the end, and is no longer marked as not working. What isn't credited was written for this fork.

- **Full speed.** The PC's processor is recompiled to native code of the Mac (`i386drc.cpp`; Apple silicon only, Intel Macs keep the interpreter). Fights run at 293 to 386% of full speed on an M1 iMac, measured without window and frame limiter; with MAME's interpreter, it is about 17%. From power-on into the opening it takes about 17 seconds instead of over two minutes without the limiter, and about 33 with it. In a window with the Metal renderer, fights ran at 257%, and at normal speed exactly at 100%.
  - The results are the same as the interpreter's, to the cycle. A test version executes every piece of code both ways and compares registers, flags, memory and cycles: no difference in 35 million pieces from four scenes.
  - One simplification: the Mac has no 80-bit numbers, so the floating-point unit calculates with 53 bits instead of 64. While the recompiler is on, the interpreter does the same. `-nodrc` switches the recompiler off and restores the 64 bits.
  - The timers of the sound processor and the PC's memory refresh interrupted the emulation 430000 times a second. Now they are worked out when somebody looks at them.
- **The picture at power-on** (TAITOWOLF SYSTEM) is shown until the game switches to the Voodoo. [based on MAMEdev]
- **The first start goes straight into the game**. With blank settings it used to end in the test menu. The settings are the ones the game writes itself.
- The board interrupts the PC with every picture. MAME only did that when a coin was inserted. The game uses it for the coin switches, the credits, the coin counters and a check for jammed coins. Coin counters and coin locks are emulated too.
- The BIOS switches off a part of its ROM before it starts DOS, which MAME ignored. DOS then didn't find enough room for a memory window, showed a warning that nobody could see, and waited ten seconds for a key.
- Saved states contain the PC's memory and chip registers. Without them, loading one stopped the game.
- **Loading a saved state no longer drops drawing commands**. MAME emptied the Voodoo's queue in its memory after loading. The game then waited for picture changes that never came: it ran on, but got stuck at the next restart, for example when opening the test menu. This applies to every game with a Voodoo or Voodoo 2 that uses this queue.
- The last column of the picture was missing: 383 instead of 384 pixels. 3dfx's software gives the chip the width minus one, Konami's the full width.
- The picture frequency is 59.81 Hz, as the game sets it in the card's clock chip, instead of 59.89 Hz.
- The PC's clock has the right time, as the test menu shows. It started at 0:00 before. The BIOS waits for the next second by asking the clock chip a fixed number of times, and MAME answered faster than a real board can.
- The three buttons have their names in MAME's input menu (guard, weak attack, strong attack), and 13 switches without any function are gone.
- It starts reliably. MAME 0.289 often stops with a fatal error right away, because the PC's I/O chip has random addresses until the first reset. How often depends on what is in memory: 22 of 24 test starts failed in one round and 6 of 24 in another. None of 48 failed with the correction. [MAMEdev; start values for the remaining registers were added]
- **Music, sound effects, voices, reverb and chorus.** The sound CPU (a variant of the one on other Taito boards), the banks of the sample ROMs, the volume chip and the messages from the PC were worked out from the sound program and the game itself. Two pairs of ROMs were in the wrong order in MAME.
- The effects processor, a Zoom ZFX-2, has no documentation and isn't emulated in MAME. MAME's notes call it the same as the TMS57002 of older boards, but it takes different instructions. Its instructions were worked out from the program that the game loads into it, and are listed in `zfx2.cpp`.
- The music of the character select screen was compared with the original soundtrack: the same notes, tempo, pitch and stereo sides, the level follows it within 1 dB, and the width of the stereo image (mostly reverb and chorus) agrees within 1 dB on average. The soundtrack has more treble and less in the lower middle range. It isn't known whether that comes from the board or from the mastering.

### Additional information:

- F2 opens the test menu at any time. Press it again before leaving the menu with the last entry, or it opens again.
- **The sound is mono by default**, that is the game's factory setting. For stereo, choose the third entry (サウンド設定) in the test menu, then the third line (出力), and press right. The last line goes back; answer the question with button 1.
- A coin key can be held as long as you like, the game always sees a short pulse. A real coin switch that is closed for more than half a second makes it report an error.
- In busy scenes, the game itself drops pictures and slows down for a moment, 1 to 6% of the pictures in the five games that were counted. MAME's times for the processor are approximate, so it isn't known whether a real board does this as often. With the processor at 125% ("Overclock CPU" among MAME's sliders, only with `-cheat`), almost none are dropped.
- White bands that sweep over the walls of the arena are part of the game.
- Open: what the other bits of the sound board's control port do, and how the picture interrupt is acknowledged (reading the switches is an assumption). MAME takes the clock cycles of all floating-point instructions from the wrong rows of its table; in this game the errors nearly cancel out, so this was left as it is.
- Raiden Fighters (`rdft`) and Raiden Fighters Jet (`rfjet`) have the same processor core and run about 20% faster, because it accesses plain memory directly. Everything else about them is unchanged: after 40 seconds, the complete state of the machine is the same as without this. A start value in their sound chip (YMF271) was random and could bring up a message for MAME's developers on the screen; it is zero now.

## Taito's other Zoom boards (RayStorm, G-Darius Ver.2, G-NET)

The correct sound of the Wolf board showed two mistakes in the emulation of the synthesizer that these boards share:

- The volume steps of its voices were a guess in MAME, 1 dB each. They are a small floating-point number, 6 dB for every four steps. The sound programs of RayStorm, G-Darius Ver.2, Psyvariar and Psychic Force 2012 all correct for exactly these steps. The effect sends are at full volume now; they were halved to make up for the guess. The balance of the instruments changes slightly. Shikigami no Shiro's demo gets about 2.5 dB louder, those of eight other games change by 1 dB at most. Measured against their soundtracks, RayStorm's demo and Psyvariar's opening are about as close as with MAME's steps, so the evidence for the new steps is in the sound programs, not in the recordings.
- When all voices are busy, the quiet ones make room for new notes. Audible notes used to be cut off instead, for example in Shikigami no Shiro. [MAMEdev]

## Cruis'n Exotica (Midway Zeus 2)

In MAME 0.289, the other cars are black shapes, nothing has light or shade, the cars have no shadows, and the game is marked as not working. Here all eleven courses can be played at full speed, and version 2.4 (`crusnexo`) is no longer marked as not working. What isn't credited was written for this fork; how the chip draws was worked out from the microcode that the game loads into it, from the game's program and from films of real machines.

- Changes made in MAME after 0.289: the game's clock has the right speed, the picture interrupt comes at the line the game asks for, the cars have their colors, the nearest piece of road isn't missing, and the gears can be chosen. "Shifter Type" in the Machine Configuration menu offers buttons, up and down, or a real shifter. [MAMEdev]
- **Light and shade.** Every corner of a surface has a brightness, from black to twice as bright as its texture. The night courses, tunnels, spotlights and the display need it. In the car menu, the cars are lit by the angle of each corner to the light, with the game's own light table.
- **Shadows under the cars.** The game draws each of them with a direct command that MAME ignores.
- **What hides what.** One register says how much nearer something has to be to be drawn. MAME after 0.289 takes it for a lower limit of the depth; then the dark panel behind the girl with the flag covers the girl too, and the ring of the rev counter gets dark stripes. Another bit marks things that must not hide what is drawn after them, like the shadows and the glow of the brake lights.
- **Textures run straight across a surface**, as on the real machine: the chip gets no numbers from which it could correct the perspective. MAME after 0.289 corrects it, which makes the lines on the road about a seventh too long. Surfaces with four corners are drawn as such and not as two triangles.
- Pictures with holes, such as trees, fences and letters, keep their thin parts and edges. MAME leaves out every pixel next to a hole.
- Surfaces cover every line and every pixel they touch, as on the real machine. Some dark dots between road and hills belong to the game; a real board shows them in the same places.
- **Speed.** Races run at 227 to 270% of full speed on an M1 iMac, measured without a window and frame limiter, and never below 208% in any second. In a window with the Metal renderer it is 190%, and at normal speed exactly 100%. A picture has up to about 6000 small surfaces; they are drawn in bundles by several threads. That gives the same pictures as one by one and is about half as fast again.
- Saved states contain the light table.

### Additional information:

- **The first start asks for the controls**, in small dark letters: hands off, wheel fully left, wheel fully right, gas fully down. Confirm each step with F2 while holding the control. After that, it isn't asked again.
- If the wheel isn't turned in that step, the game accepts it anyway and then treats the smallest movement as full lock. Such a calibration is corrected at the next start.
- In the menus, the wheel chooses and the gas confirms. The view buttons change the car set, the driver and the color. With manual transmission (M), the car doesn't move until a gear is chosen.
- Keys: left and right arrow, gas left Ctrl, brake left Option, view buttons C, V, B and N, gears left Option, Space, left Shift and Z. The brake and the first gear share a key, which only matters with manual transmission; change one of them in the input menu then.
- The sound is quiet at first. The key = turns the game's own volume up, to 30 at most, - turns it down.
- Only version 2.4 was available. The six earlier versions of the game use the same code, but are still marked as not working. Skins Game got the changes from MAME as well, untested. The new drawing rules are used for Cruis'n Exotica and The Grid.
- Not emulated: the force of the steering wheel and the moving seat.
- **Linked cabinets**, see *Linked cabinets on Midway Zeus 2*. Each copy needs *Link* switched on and its own *Linking I.D.* in the DIP switches: Master #1, Slave #2 and so on.
- Texture position: sideways, textures are shifted by half a texel. With that, letters have their full dark outline on the left, as in the film of a real board, and the error of the credit line is 10 to 36 percent lower in four pictures. From line to line, no shift fits best.
- Brightness and texture are kept within their limits in parts of a surface that are narrower than a pixel. Otherwise there would be stray black dots on the cars. The same rule is used for The Grid; it fits the films of both games.
- Brightness and colors of the films depend on the camera, so only differences within a picture were compared.

## The Grid (Midway Zeus 2)

In MAME, the game runs, but nothing has light or shade. Here it looks like the real machine, and version 1.2 (`thegrid`) is no longer marked as not working. The rules come from Cruis'n Exotica, which uses the same chip, and were checked against a direct recording of a real board (YouTube eT1JIyBBnsw; match start at 346 s, lift at 341 s).

- **Light and shade.** Characters are lit by the angle to the light. Arenas have a fixed brightness per corner that gets weaker with the distance: dark stands, bright floors. Nine surfaces were measured, from the dark blocks to the floor; the recording is 1.07 to 1.14 times as bright as our picture on all of them.
- **No more lines through flat pictures** such as the title, and no dashes under "Insert Coins". Texts are sharp.
- **Speed.** A match runs at 251% of full speed on an M1 iMac (without a window and frame limiter).

### Additional information:

- **Not faults:** the match clock runs about 1.6 times as fast as a real one, on the real machine too (25.8 seconds in 16). When you stand with your back to a wall, the camera can slip behind it and see black. The thin line beside "Tower 1" in the lift is there on the real machine as well.
- Controls: the arrow keys or the left stick walk; A and D, the right stick or the mouse turn. Fire is Space, jump left Ctrl, the super move left Option. The mouse has to be switched on in MAME. In MAME, turning is a hundred times too slow and shares the arrow keys with walking; both are changed here. The trackball's up and down does nothing in a match. A game costs two credits. Start skips the search for other machines.
- The first start restores the factory settings and waits 30 seconds, or for a button.
- **Linked cabinets.** Several copies of MAME play the versus mode together, see *Linked cabinets on Midway Zeus 2*.
- Not tested: name entry with the keypad, the end of the game, versions 1.1 and 1.01 (still marked as not working). The sound wasn't compared with a real machine.
- Two of the chip programs (`pm3dli`, `px3sl`) should have light as well, but were never seen in use; they are drawn without it. The light color in render register 0x0b is ignored, because the recording shows no effect.

## Mortal Kombat 4 and Invasion: The Abductors (Midway Zeus)

In MAME, both games run, but nothing has light or shade. What is different here:

- **Light and shade.** Each corner of a surface has a direction, the games send the direction of the light, and the angle between them picks one of 128 brightness levels from a table. Mortal Kombat 4 loads a table for each material, with highlights for metal and skin; Invasion has a single one. In Mortal Kombat 4, light only darkens: the pictures are darker than in MAME, as on the real machine. In Invasion, it can also make things brighter.
- Checked against a film that shows a real Mortal Kombat 4 board next to MAME (YouTube 1sGbYLWFH5g). In the furnace arena, wall, skulls and floor have 0.75, 0.67 and 0.68 of the unlit brightness; the film gives about 0.76, 0.65 and 0.6 to 0.7. Invasion's light has double strength. This was measured in a film of a real cabinet (YouTube zJEaJstreOg, Chicago mission from 210 s): four surfaces need 1.85 to 2.15 times the strength of Mortal Kombat 4's rule.
- **From official MAME** (d1e9f7db99, by JvM): the last line and the last column of the picture no longer freeze, and there are no green dots around Mortal Kombat 4's round timer.

Additional information: only Mortal Kombat 4 version 3.0 and Invasion version 5.0 were tested. Version 1.0 of Mortal Kombat 4 uses other command numbers and may stay without light. Sound and the accuracy of the guns were not checked.

- **Invasion's last stage no longer freezes.** In the alien lab, the game stopped for good when an alien's shot broke one of the glass tanks. The game then credits a player who doesn't exist and reads a text from an address without memory, where MAME answers with ones for ever. The board's memory very probably repeats there; with that, the game finds an empty text and goes on. The game itself is unchanged.
- **Complete small text.** Corners were rounded to every second pixel. In Invasion's small font, the letter I disappeared ("N T ATE AL EN SELF DESTRUCT?"), and other letters lost a column. Now they are rounded to single pixels.

## Linked cabinets on Midway Zeus 2 (The Grid, Cruis'n Exotica)

The cabinets are connected by FireWire. MAME has the two chips, but throws away what they send. Here, copies of MAME can be connected by network.

- **Two computers:** `mame4p thegrid -comm_remotehost <address of the other one>` on both. With more, put all addresses in the list, separated by commas; the own one may be in it.
- **One computer:** every copy needs its own port, `-nvram_directory` and `-cfg_directory`, for example `-comm_localport 15120 -comm_remotehost localhost:15121` and `-comm_localport 15121 -comm_remotehost localhost:15120`.
- Start them within a few seconds. In The Grid, don't press Start while it searches for other machines. All need the same version of the game.
- The copies wait for each other about every millisecond, because the games pass their turn around several times per picture. So all run as fast as the slowest one. If one is paused, the others go on after a quarter of a second, and the link breaks after three seconds.
- Lost packets are sent again, and packets arrive in the order in which they were heard by their senders. Without that, The Grid restarts.
- Tested on one Mac: The Grid with three copies, a whole match with 10% of the packets thrown away on purpose; Cruis'n Exotica with two copies, the start of a race. In a linked match with three, The Grid's clock runs at 89% of the pace of a single player's; whether that is so on the real machines isn't known.
- A firewall that asks for permission, such as LuLu, holds the packets back until it is answered, without an error message. Allow `mame4p` on every computer, and the UDP port (15112 unless changed).
- Not tested: real computers apart, Wi-Fi, more than three cabinets, a whole race of Cruis'n Exotica. Saved states made without a link don't load in a linked copy, and loading any while linked breaks the link. There is no protection: only use it in a network you trust.

## Midway Quicksilver II (Hydro Thunder, Offroad Thunder)

These boards are PCs. In MAME 0.289, both games (`hydrthnd`, `offrthnd`) stop in the PC's BIOS, before the disk is read. Here **both can be played at full speed and with sound**. They are no longer marked as not working. The two older versions of Hydro Thunder (`hydrthnd101b`, `hydrthnd100d`) still are, because their disks weren't available. All of this was written for this fork.

- **Hydro Thunder's I/O board, called Diego**. Nobody has read out its microcontroller, so its behaviour is simulated. The game talks to it over a serial line; the frames, the check sums and the meaning of nearly every bit were worked out from the game's own program, which still contains the names of its functions. They are listed in `midqslvr_io.cpp`. Steering wheel, throttle, the four buttons, five coin slots, service credits, volume, the test switch, the DIP switches, lamps, coin counters and the motor of the steering wheel (as outputs) work. The board resets the PC when the game hangs, as the game's watchdog test expects.
- **Offroad Thunder's I/O board, called Magicbus**, is simulated in the same way. It is a relative of Diego with longer messages. Steering wheel, both pedals, the gear lever, nitro, the three view buttons, coins, service credit, volume, the test switch and the DIP switches work, and as outputs the lamps, the motor of the steering wheel and the cabinet's own speedometer and rev counter. The board resets the PC when the game hangs, and counts how often that happened.
- **Network card**. The disk image of Offroad Thunder comes from a cabinet that was linked to others. With "Linked Play" on, the game wants its network card, an SMC with a Realtek chip, and stays in its test menu without it. MAME had this card only as an empty shell. Whether two copies find each other wasn't tried.
- The serial port of MAME's PCs took a waiting queue of exactly 16 characters for an empty one and lost them, so that Offroad Thunder never got an answer from its I/O board.
- Letters and signs in Offroad Thunder aren't hollow or full of holes. When 3dfx's start-up code tests the texture memory of the Voodoo 2, it leaves a filter for transparent colors turned on, and relies on the reset that follows to turn it off. This can concern all games with a Voodoo 2.
- **Sound**: music, engines, effects and speech. It comes from the Yamaha YMF740 on the motherboard, for which MAME only had the FM synthesizer that this game doesn't use. The chip plays up to 32 voices from the PC's memory and runs two programs that the game loads into it; `ymf740c.cpp` simulates what they do. How the chip interpolates and filters was worked out from a table in the game, and then checked with a recording that somebody made directly from a board (YouTube trs-uTRO3S0, both outputs): pitch and tempo are the same, and on the "Get Ready" screen, the level of every frequency band from 56 Hz to 11 kHz agrees within 0.6 dB, on both outputs.
- The cabinet has two speakers at the top and a subwoofer, which the game calls SEAT. The board has one output for each, not left and right, so both are played in the middle here. The seat gets half the level of the speakers. That was chosen by judgement: at full level the engines drown the music, and nothing is known about the filters of the cabinet's amplifier. "Seat Rumble" in the volume menu of the test menu changes it.
- **Races load without breaks in the sound, and take as long as on the real machine.** A second thread reads and unpacks the disk image, and reads ahead. MAME does this while the game stands still, and on a slow drive, one small piece can take 0.1 seconds. MAME's emulated disk is also about twenty times as fast as a real one, so that a whole track would arrive within a few pictures. Hydro Thunder has a disk as in 1998 here: 5400 revolutions per minute, 10 MB per second. What the cabinets really had isn't known, but with it, "Get Ready" stays on the screen as long as on two real machines (filmed or recorded: YouTube cec_Epxcgag, XTnLEz1nD4o, eNxJXBrBJKw, trs-uTRO3S0, Rb64BFGafHY):

  | Track | Real machine | MAME4P |
  |---|---|---|
  | Arctic Circle | 6.7 s | 6.7 s |
  | Greek Isles | 6.1 s | 6.2 s |
  | The Far East | 6.5 s | 6.3 s |
  | Ship Graveyard | 7.8 s | 7.6 s |
  | Thunder Park | 5.3 s | 5.1 s |
  | Nile Adventure | 8.5 s | 7.5 s |

  "Hard Disk" in the Machine Configuration menu can be set to "Fast": 4.4 seconds for Arctic Circle, and about 12 seconds less for the start of the game. Offroad Thunder always has the fast disk. "Prepare to Race" takes 9.6 seconds with it, and 8.1 on a real machine (YouTube HSO4K0eessA); with the disk of Hydro Thunder it would be 15, because the emulated processor needs longer than a real one for the search in the game's file list.
- **No flickering in the first line of Hydro Thunder**. A few blue pixels at the top left came and went 30 times a second. They were left over from a test at the start. After it, the graphics library of 3dfx clears the whole picture memory with a command of the Voodoo 2 that MAME didn't know. The first line is black now, as in the direct recording of a real board. This can concern all games with a Voodoo 2.
- When a game changes its picture while the monitor is in the middle of it, the next, complete picture is shown as well. MAME kept the torn one on the screen until the next change. Offroad Thunder does this 30 times a second, so every picture on the screen was a torn one, now it is every other one, as on the real machine. The messages during the start of both games come in time, and there is no grey bar above them any more. This concerns all games with chips from 3dfx.
- **Full speed**. The recompiler of the Taito Wolf is used here too (Apple silicon only). It had to learn that programs with the DOS extender by Phar Lap protect the first 4 KB of memory to catch mistakes, that the disk controller can load programs by itself, and how to calculate with 24-bit numbers, which the game selects for its 3D. Races run at 172 to 259% of full speed on an M1 iMac, with sound, measured without window and frame limiter. With the interpreter it was about 23%. The game tells the 3D chip about 28 times per picture to finish what it has so far. MAME waited for its drawing threads every time, although nothing depends on it; for this game it doesn't any more, which made races about 15% faster. Offroad Thunder's races run at 137 to 219% of full speed, 173% on average. It draws 30 pictures per second and spends the rest of its time in a loop that looks at the processor's clock. This loop is skipped, up to the last few microseconds, which makes races 14% faster and the menus two and a half times as fast. The pictures come at the same times as without it.
- Floating-point results with 24 bits are more exact in the interpreter as well. MAME also cut the operands to 24 bits, and results that are too large or too small for such a number, which a real processor doesn't do. This applies to every PC game in MAME that selects this precision.
- The picture has 512x400 pixels at 57.48 Hz, from a table in Hydro Thunder.
- The cabinets have neither a VGA card nor a keyboard or mouse, so they are gone.
- The BIOS gets what it expects from the board: the description of the memory module, a temperature sensor, the bus clock, the extended commands of the keyboard controller, a flash memory it can write to, and a jumper ("BIOS Configuration Jumper" in the Machine Configuration menu; "Configure" opens the BIOS setup). The battery-backed memory has both banks of 128 bytes, MAME had 64 bytes. It starts with the settings that the BIOS writes itself, otherwise the first start would wait for F1.
- The power management interrupt (SMI) of the PIIX4 chip, without which the BIOS waits for ever.
- Three mistakes in the processor core. After such an interrupt the flags weren't restored, and an interrupt that is still held was taken again and again. The cycle counter also counted the rest of a time slice that a device had cut short; during the BIOS's speed test, it ran 266 times too fast.
- The disk image of Hydro Thunder says it has 255 heads. Its boot sector needs 128, which is what the BIOS makes of a real drive of this size, so MAME reports the drive the way a real one does. The image isn't changed. MAME calls both images bad dumps, but all their files are intact.
- The processor has its real clock, 333 MHz; Hydro Thunder refuses anything below 320.

### Additional information:

Both games:

- The very first start takes about 15 seconds longer, because the BIOS stores its configuration in the flash memory.
- Settings, high scores and statistics are on the game's hard disk. MAME keeps the changes in its `diff` folder, the image itself stays as it is.
- Save states don't work yet on these boards.
- To see the messages of the BIOS or change its settings, start the game with `-pci:1 virge -board4 fdc37m707_kbd`.
- Two short beeps at the start are the game's, from the small speaker of the PC.
- The very first race after a start can begin with a tiny break in the sound, because much of the game's code is translated in this moment.
- Open: the network play between cabinets, how long the board waits before it resets the PC (10 seconds here, a guess), and what the rest of its small memory is for.

Hydro Thunder:

- Boost is also the start button (button 1), and accepts in the menus. The steering wheel chooses, the throttle goes forward with up and into reverse with down, and rests in the middle. F2 opens the test menu: volume down and up (`-` and `=`) move the cursor, F2 or Boost selects.
- If the loading takes too long for you: *Machine Configuration > Hard Disk > Fast*. The original speed is the default (see above).
- The game's own volume is at 41%, the factory setting. The volume menu in the test menu has it as well as the seat, the demo's volume and the demo's music on or off. `-` and `=` change the volume during the game.
- Only version 1.01b was available. Versions 1.00d and the other 1.01b use the same emulation, but are untested and still marked as not working.

Offroad Thunder:

- **At first it is almost silent.** The disk image has the settings of its former owner: a volume of 6%, a silent demo, two credits per race, and 32 credits left. `=` makes it louder during a race, but only until you quit. To get the factory settings for good, open the test menu with F2, then press `=` four times, F2 (Utilities), `-` twice, F2 (Full Factory Restore), `=`, F2 (Yes), 9 (back), `=` four times and F2 (Start the Game). This also resets the high scores.
- Keys: 5 coin, 1 start, left and right steer, left Ctrl is the gas, left Alt (Option) the brake, Space the nitro. The menus are chosen with the steering wheel and accepted with the gas. With manual transmission, X shifts up and Z down. The gear lever starts in neutral, so shift up first. The gear lever can also be set to three sticky or toggling buttons or to a real lever ("Shifter Type" in the Machine Configuration menu). C, V and B are the three views.
- In the test menu, `=` moves the cursor down and `-` up. The manual says the opposite, but this is how the program works.
- The picture can be torn for a moment when much is moving: the game shows a new picture as soon as it is finished, without waiting for the monitor.
- White signs with a red edge at the border of the picture are the game's arrows for rivals that are close. They are also in the film of a real cabinet (YouTube HSO4K0eessA).
- The outputs `digit0` to `digit2` are the speedometer, `tacho0` to `tacho12` the rev counter, `lamp0` to `lamp7` and `led0` to `led3` the lamps, and `wheel` the motor of the steering wheel.
- The front speakers and the seat are played in the middle, as for Hydro Thunder, with the seat at half the level.

## Four more games

- Akai Katana (`akatana`) and DoDonPachi SaiDaiOuJou (`ddpsdoj`): enabled. MAME has the code but leaves both games out, at the request of the rights holder, exA-Arcadia.
- Racin' Force (`racinfrc`): the road and scenery are drawn (they were a blue pattern), the controls are fixed and the gear shift is shown on screen. This comes with MAME's later work on all Konami GX games: transparency, priorities, saved settings and the 056734 security chip. [MAMEdev]
- Silent Scope (`sscope`): the scope can be shown as a lens over the main screen. See *Konami Hornet* above. [aderumier]

## M2 and Hyper Neo Geo 64

- `-supersample 2` draws the 3D at twice the resolution and averages it down, for smoother edges. The Hyper Neo Geo 64 goes up to 4. It is also in the menus, and is off (1) by default. [TrickoUK]
- Save states work on both boards, including with recompiled PowerPC code.

## All recompiled CPUs

- Fixes memory corruption that could crash 0.289 on exit, and three bugs in the Apple silicon recompiler. [MAMEdev]

## Other features

- **Loading a saved state during play is reliable**. The threads that draw 3D graphics kept drawing into the picture memory while a state was being loaded into it. MAME then took the file for damaged, gave up in the middle and went on with half of the old and half of the new state; in Psychic Force 2012, about one attempt in four crashed. Loading now waits for these threads, as saving always did. This concerns all games whose graphics are drawn in separate threads.
- `-run_ahead 1` to `4` hides that many frames of a game's own input lag, at the cost of speed.
- Vector monitor simulation with HDR: see `docs/vecbeammame`. [VecBeamMAME]
- On HDR-capable screens, the M1 iMac's included, ordinary games are shown at normal brightness from the first frame. They started up to 1.85 times too bright and took about seven seconds to settle. Fixed for this fork. They gain nothing from HDR and don't use it any more since Release 1.2: it cost two more passes over the whole screen for each picture, which slowed down the emulation by a fifth on the M1. `-bgfx_hdr 1`, the default, means HDR for vector games only, 2 means all games, 0 none. Recording with `-bgfx_avi_name` works without HDR, too.
- The picture takes less time from the emulation. MAME asked macOS with every picture to show or hide the mouse pointer, which made macOS set up the pointer's area in the window again; if the pointer was over the window, this could take milliseconds. And the processor no longer sorts the pixels for the graphics chip. This matters for games with little reserve, in full screen most of all.
- New code is translated a bit faster on Apple silicon: jump labels have numbers instead of names, and the size of the cache lines is asked once.
- The mouse aims in all lightgun games by default: `lightgun_device` is `mouse` instead of `keyboard`. The arrow keys still work, and other games don't get the mouse. MAME didn't hold on to the pointer in a window when a setting like this turned the mouse on; now it does. *P* pauses and lets go of it. In Teraburst, the right mouse button throws bombs.
- Sound on the Mac keeps 30 ms in reserve, like MAME on Windows. There was no reserve, so every late picture interrupted the sound. `-audio_latency` changes it, in steps of 20 ms; 0 stands for the 30 ms.
- Other programs hold up 3D games less. The graphics of many 3D boards are drawn by several threads. On the Mac, these had a lower priority than MAME's main thread, so when a browser or another program was busy, macOS could stop them for up to 100 ms, and the main thread had to wait: the picture jerked and the sound broke off. They have the same priority now. Next to a heavy extra load on the processor, the sound of a race in Hydro Thunder broke off once in 22 seconds, and 50 times in 25 seconds with the lower priority.
- Games with an ATA hard disk or memory card (the two above, Konami Cobra, Killer Instinct, the G-NET games and others) no longer wait for the Mac's drive while they load. A second thread reads and unpacks what the game asks for, and the next megabyte. While the game loads nothing, it also reads the rest of the image once, if it is smaller than 2 GB, so that everything comes from the Mac's memory from then on. The game itself notices nothing of this: Hydro Thunder and Offroad Thunder gave the same pictures from a slow external drive and from the internal one.
- About 15 seconds after the start, games stood still once for 25 to 100 ms, which could interrupt the sound: macOS saved the state of MAME's windows, to open them again after a restart of the computer. MAME makes no use of that, so it is turned off.
- Once in the first seconds after a start, macOS hands out no picture buffers for about a second. Every game stopped for that long, with a gap in the sound. Now only the picture stands still for that moment.
- States of games with a lot of memory are saved and loaded by all processor cores. Knights of Valour 3 HD would take 34 seconds to save, and takes 2.6. Mushihime-Sama takes 0.07 seconds instead of 1.26, and Fighting Wu-Shu 2nd! 0.1 instead of 0.54. This concerns states of 64 MB and more before packing. The files are a little larger, have the same format, and older versions can read them.
- Rollback netplay: `-netplay_host <port>` and `-netplay_join <host:port or room code>`. Every player needs the same release of MAME4P. PlayStation-based boards and the Konami M2 may lose sync. [coinmates]

Joining by room code uses public BitTorrent trackers and STUN servers, which see your IP address.

## What was tested

All tests were made on an M1 iMac, most of them by script and without a window. Unless it says otherwise, the sound was measured and not judged by ear.

**Shared code.** Many changes are in parts of MAME that other games use as well. During the work, a selection of such games was run with and without the changes each time. They gave the same pictures, apart from the improvements described above and a few pictures that came a moment earlier or later. MAME's own check of all systems reported nothing.

**Konami M2.** Tobe! Polystars, Battle Tryst, Heat of Eleven '98, Total Vice and Evil Night were played from power-on, with save and load. All 13 movies on the Battle Tryst disc were compared with FFmpeg's decoder: in 11,375 pictures, no value is off by more than 3 out of 255. The endings and the staff film were started in place of the opening movie, not by finishing the game. A test program with 458,622 floating-point results, including every kind of exception, gave the same results with and without the faster PowerPC code.

**Hyper Neo Geo 64.** Fatal Fury Wild Ambition and Samurai Shodown 64 were played from power-on, with save and load. The other games on this board weren't available, so the changes for them are untested.

**Konami Cobra.** A script played Fighting Wu-Shu 2nd! through all nine stages to the staff roll and the name entry, twice, against different opponents. It also tried a game with two players, the automatic mode, and every entry of the test menu against the game's manual. Settings, rankings and credits are kept as they should. A demonstration fight was compared with the same one in a video of the real board. The game's graphics program has 122 test scenes with checksums from the real chip. They confirm how colors are stored, rounded and spread over the screen (see the notes in `cobra.cpp`).

A script drove all four race courses of Racing Jam DX to the finish, with the race clock stopped, up to the results and rankings. It reached the name entry with a shortened race time. It also played the gymkhana at random, but didn't finish it, and went through the test menu with the disk, sound memory and input checks. Screens and the night course were compared with a video of a real cabinet. In the four races, each refresh had a new picture. In a minute of sound from two of them, there were no gaps. Loading a state gave exactly the same pictures.

**Konami NWK-TR.** A script drove all three courses of Thrill Drive, the day course of Racing Jam and Chapter II's BANK to the finish, with the race clock stopped, up to the results and rankings. The other courses of both Racing Jam games were driven for about 80 seconds each. The name entry of Chapter II was reached with shortened lap times, and its record was still there after a restart. Pictures and controls were compared with videos of a real board, a real Chapter II and a real Thrill Drive cabinet. The sets with an H-pattern lever were only tried in the test menu's input check. With sound output and the normal speed limit, all three ran at a steady 100% for 25 seconds in a race; this was measured without a window.

**Konami GTI Club and related boards.** GTI Club was started cold and after a reset, and driven with the wheel to both sides. Only its European version was tested. A script played Operation Thunder Hurricane with two guns for eight minutes, through missions in the air, a village, a town, the desert and a rail yard, and also with the joystick. The gun board counted no network error in 27,448 exchanges. The aim was compared with the numbers in the test menu, and in play with the average place of about 300 shots at eight points (3 to 5 pixels to the left, 1 to 4 higher). The guns were moved by the script, not with a real mouse. The American version (`thunderhu`) wasn't tested.

All three courses of Hang Pilot were flown for about 50 seconds by a script. The start, the menus, the service mode's grid and the courses were compared with the films above. Its speed was not measured in a window.

The demos of Solar Assault and Winding Heat were compared with the films above. Three possible rules for the filter were compared with the film of Solar Assault, and only one fits. A script played GTI Club, Solar Assault, Operation Thunder Hurricane and Winding Heat for up to a minute and a half each, and drove two cars in Winding Heat with all three views.

Midnight Run (`midnrun`) and Jet Wave (`jetwave`) pass their self-tests. A script played all three courses of both for about a minute each. Crash barriers, hedges and lane lines of Midnight Run are complete, and in Jet Wave, trunks and boats don't show through sand and water. Both run at more than 400%. There was no film of a real machine to compare them with.

In all of these games, a state saved in play or in the demo went on with exactly the same pictures in a newly started program.

**Konami Hornet.** A script played each of Gradius IV's nine stages for almost four minutes, with a ship that couldn't be destroyed, and a game of each of the four others for about two minutes. All five passed their complete self-test, Gradius IV and NBA Play By Play also at 15 kHz. States were saved at 164 moments of eight games on this and related boards, and each was loaded in a newly started program. All but one went on with exactly the same pictures; that one, in Teraburst, was a picture ahead.

The scope's new pictures were counted for nine seconds in the first mission of both Silent Scope games and of `sscopevd2` and `sscope2vd1`. For the allowance for see-through surfaces, 24 places in five missions of Silent Scope 2 were started directly, with and without it: apart from the covers, it changes a few edges and part of a distant fence. The later missions weren't played through. The text layer of Silent Scope 2 was compared with a direct recording of a real board (YouTube 5vkRHwqWe5Q) in the Tower Bridge, Norway and airfield missions, where the colors also follow the same curve in the text and in the 3D picture. NBA Play By Play's see-through panels weren't compared with a real board, as no recording of one was found.

**IGS PolyGame Master.** A script played 23 PGM games for 90 seconds each, and Virtua Bowling and Fearless Pinocchio. The intros of Knights of Valour and Knights of Valour 2 were compared with recordings of a real board (YouTube S9_RasQXjNs and uGVSDOCxjb4, the first one runs 1.8% too fast). Four games went on with the same sound after loading a state. The two exits and the fire sword were checked by the values the game gets from the protection chip, the rooms themselves weren't played.

A script played 21 stages of Flash 3-in-1's spot the difference game, and both card games for about six minutes each with random input. The combined mode was only started. A loaded state went on exactly like the original.

**IGS PGM3.** A script played Knights of Valour 3 HD from power-on for 226 seconds: loading, film, demo, coins, instructions, mode, character and stage selection, and the first fights. Two such runs were the same in all 13,560 pictures and the whole sound. States saved in the film, in the demo, in the menus and in a fight went on with exactly the same pictures and sound in a new program. A second player joined, and the service menu, the income pages and the factory reset were used. About 1,700 drawing jobs, two for each picture, were also done by the official drawing code, without a difference in a single byte. The recompiler was compared with the interpreter in 13,000 random programs, which don't cover Thumb code. Only the first stage was seen in play. Of other games, 31 that share the changed code gave the same pictures and sound as Release 1.1 for 40 to 95 seconds, among them games on PowerPC, SH-2, SH-3, SH-4, MIPS, x86 and ARM processors. 23 of them were also continued from states of Release 1.1, and the speed of six was measured: it's the same.

**Taito Wolf and other Zoom boards.** A script played Psychic Force 2012 on its own: the story mode to the ending with two characters, the normal mode to the entry of the initials with two more, shorter games with four others, two players against each other, losing, continuing and running out of time. The best times are kept after switching off. All pages of the test menu were opened. After loading a state, the game continues like the original: of 76 million bytes, 11 differ after a second, and those are the address of the last floating-point instruction and a timer of the test itself. Three recordings of up to 170 seconds have no clipping, clicks or gaps.

All 28 songs of the game and a number of its sound effects and voices were played on the emulated sound board alone. The effects processor was compared with a separate calculation of the same reverb and chorus; the difference is at least 94 dB below the signal. RayStorm, G-Darius Ver.2, Shikigami no Shiro, Psyvariar, Night Raid, RayCrisis, Super Puzzle Bobble, XII Stag and ZOOO were run as well.

**Cruis'n Exotica.** A script played it from the first start: the controls, all eleven courses until the time was up, the results, the continue screen and the demo. It always steered straight ahead, so no race was won and the name entry wasn't seen. The starts in Hong Kong and Atlantis were compared pixel by pixel with a film of a real board (YouTube 3N-8eM-wrYk): with the same car and camera, the correlation is between 0.85 and 0.99 in 15 parts of the Hong Kong picture. Bundled drawing gave the same pictures as drawing one by one in 165 of 165 pictures from all courses. After loading a state in a race, time, speed and place were the same after seven seconds, while small things like bubbles moved differently. The sound has no gaps or clipping, but wasn't compared with a real machine.

**Hydro Thunder.** A script tried coins in all five slots, service credits, the choice of track and boat, the first 12 seconds on each of the eight tracks that can be chosen, two races on *Lost Island* until the time was up, one to the finish line with the clock held (seventh place, initials, high score table), all three views, the test menu with its switch, lamp, calibration and watchdog tests, and a changed volume after a restart. Ten minutes in one go had no communication error with the I/O board. The two bonus tracks behind the locks were only started directly. In a test version that executes every piece of code both ways, the recompiler and the interpreter agreed on 129 million pieces: Hydro Thunder's start, demo and race, Offroad Thunder and Psychic Force 2012.

Its sound was recorded for ten minutes of play: it was only silent for a second at the end of two races, nothing was clipped, and the game answered every request of the sound chip in time. The two outputs were compared with a recording made directly from a real board (see above), the start of a sound even sample by sample. The menus, the "Get Ready" screen and three pieces of music were compared, the engines only roughly, because they depend on how somebody drives. The game's own sound test plays TOP and SEAT where they belong. All ten tracks, the two bonus tracks included, gave the same pictures with and without waiting for the 3D chip (37,940 pictures).

**Offroad Thunder.** A script played it from the untouched disk image: coins, start, the choice of mode, track, truck and transmission, races with both transmissions until the time was up, the continue countdown and the demo. With the race clock held, it followed the path of a computer truck over three laps to the finish line (11th place, results, continue). A race shortened to one lap and without rivals was won: the winner's screen, the initials, the ranking and the free race followed, and the record was still there after a restart. All eight tracks, forwards and in reverse, were started directly and driven for ten seconds, with different trucks. *Demolition* and *Snag the Flag* were played for half a minute each. In 16 minutes of random driving, the I/O board answered all 52,600 messages without an error, and the game never hung. When a test did make it hang, the board restarted it. The test menu showed every control in the right place, the sound test plays FRONT and SEAT where they belong, and the settings are still there after a restart. The pictures were compared with recordings of real machines only by eye.

**Loading and sound breaks.** Both Quicksilver games were run at normal speed with sound output, in a window and without, with the disk image on a slow external drive and not in the Mac's memory. Hydro Thunder had one break in the sound in two races in a row with everything in between (62 seconds), at the start of the first race. While it loads, a picture takes 7.6 ms on average and 14 at most. Offroad Thunder had one break in 78 seconds from the start of the program into a race, in the demo. When macOS does other work in the background at the same time, races can have more. Both games gave the same pictures from the slow drive and from the internal one (6,914 pictures). A test program read 6.3 million sectors through the reading thread in random order, with 267,000 changes in between, and found no difference from reading directly.

**Netplay** was only tested between two copies on one computer.

## Sega System 32 and Multi 32

MAME4P takes over the changes official MAME made to the video code after 0.289 (September to December 2026, `segas32_v.cpp`): clipping per line, mirrored sprites, layer order, opaque background pens, blending of sprites and pen priority (pull requests 16038, 16483, 16651, 17071 and 17121, by mahoneyt944, Chris Trick and dukeeeey). The change of the sound interrupt from the same time was left out: it changes nothing audible and would break existing save states.

- Title Fight: arena, audience and the black backgrounds are there; they were white or missing before.
- Rad Mobile: cars and title are see-through during changes of scene, haze behind the wiper.
- OutRunners and SegaSonic: not a single different pixel in 150 seconds of the opening; OutRunners also not in the demos of all 31 stages.

Own fix: after loading a state, the backdrop was missing until its colour changed (seen as a black ring floor in Title Fight), because MAME saves which lines are drawn, but not the lines. They are drawn again now. The format of the states is the same.

OutRunners' ground was checked in all 31 stages, with a script that drove ten routes to the goal. The road layer never has a gap. In both Greek stages (14 and 19), the picture of the sea ends too early on one steep descent, and the corner at the bottom right is black for up to a second and a half when the car is on the right. The program itself scrolls that far, and sets the backdrop to black at power-on, so the real machine probably shows it too. There was no film of a real machine to compare it with, and it was left as it is.

Three more places look as if ground were missing, but a film of a real board (YouTube `Iv7K0cAF_do`) shows them too: the green band with sea below it at the end of San Francisco's bridge (336.2 and 336.4 s), the stripes in Hawaii's green field (379.6 to 380.2 s), and the stripes in the flower field and across the sea (384.8 to 385.4 s). The field and the sea are rows of sprites, spaced for level ground, that come apart on a slope.

A loaded state goes on with exactly the same pictures as without loading. All four games run at more than 600% on an M1 iMac.

### Processor fixes

Two later changes of official MAME to the NEC V60/V70 processor were taken over: ab6dc71236 by Damian Rogers (a leftover flag that could crash the emulator, a special case in the LDPR instruction, names in the disassembler) and a40c1f0619 by hap (interrupts read past the end of a table). The processor is also used by Sega Model 1, Jaleco Mega System 32 and Seta SSV. Seventeen games with it were run for 90 seconds each with and without these changes: every picture compared is identical and the speed is the same. In Virtua Racing, the run after loading a state differs slightly from the original run.

## Sega Titan Video

MAME4P takes over the Titan Video (ST-V) and Saturn code of official MAME from December 2026, which is a good four months newer than 0.289: `stv.cpp`, `saturn*.cpp`, `sat_console.cpp`, `smpc.cpp`, the sound chip (`scsp.cpp`), the geometry processor (`scudsp.cpp`), the SH-2 processor and the 315-5838 protection chips. Mostly by Angelo Salese, R. Belmont, Peter Wilhelmsen, Matt and zanac.

- Columns '97 has sound. MAME 0.289 is silent there.
- The set `sandor` is called `sandr`, as in official MAME.
- The effects of the sound chip no longer overflow. Dead or Alive (Sega Model 2) has proper sound, and the reverb in Virtua Fighter 2 and Pebble Beach is quieter.

Written for this fork: save states. After loading one in MAME 0.289, the games read the wrong program from the cartridge and stop, because MAME copies the cartridge's ROM into place when the game selects it, and doesn't do so again after loading. MAME4P does. It also saves the pictures of the sprite chip and many smaller values that were missing. 13 games were saved at two points in play and loaded in a fresh start: twenty seconds later, every picture compared is the same as without loading, pixel for pixel.

Games with an SH-2, SH-3 or SH-4 processor on other boards (Psikyo, Cave, Kaneko, Data East, Naomi) use the same code. In short runs they play as before.

Open:

- Columns '97: after about two minutes in one scene, a hum grows until it covers the music. The reverb program of the game has an echo loop with a gain of 1.02, so the real chip must do something that isn't known here. Official MAME has the same fault.
- DecAthlete and its relatives use the new protection chip code, but weren't tested.

## Sega Model 2

Written for this fork: save states. After loading one in MAME 0.289, the games stand still and lose textures and 3D objects. The main processor and the 3D coprocessor talk through two queues that weren't saved, so each waited for the other. They are saved now, like the coprocessor's registers, the light and texture settings, the last 3D picture, the bank of sound samples and the link board.

16 games were saved by script, loaded in a fresh start, and played on with the same controls for 20 seconds. Fourteen show the same pictures as without loading. Rail Chase 2 and Zero Gunner play on correctly, but drift apart by a picture or so after a while. Not tested: loading a state while two cabinets are linked, and Model 1, which uses the same queues.

## Taito F3

Compared with digital recordings of real boards by Stefan Lindberg (mametesters.org report 4173): *Darius Gaiden*, sound test 45, and the first stage of *RayForce*. Written for this fork.

- RayForce (`gunlock` and its other versions) had left and right swapped. Its manual connects the speakers the other way round than Puzzle Bobble 4's does, and the recording agrees. The *Balance* bar in its test menu therefore works the other way round now.
- The effects chip (ES5510) gets the sound at full level, and the volume control comes after it. MAME turned the sound down to a quarter before it. RayForce's level inside the board is now within 0.3 dB of the recording. The difference is hardly audible in these two games. The volume setting now counts once instead of twice. 15 of 16 F3 games are as loud as in MAME in their demos; Command War is much quieter than the others there and is 8 dB louder here, about level with them. In the test menu, the volume bar changes the loudness less than in MAME.
- The same sound board is in Taito's JC, Ground Effects, Under Fire, Galactic Storm, Gunbuster and Super Chase games. They weren't tested.
- Speed (5 parts per million) and tone already matched.
- Open: the strength of RayForce's reverb couldn't be confirmed. Darius Gaiden's recording is 3.6 dB louder than the emulated chip, perhaps because it was raised afterwards.

## Sound conversion in all games

MAME converts the sound of every chip to the Mac's rate. The high-quality converter (HQ) is the default now; MAME's own default is LoFi. LoFi loses treble in every game whose sound doesn't run at 48 kHz already: 1.4 dB from 8 kHz and 3.3 dB from 12 kHz in Taito F3 games, measured against the real board, and more in some others. It also adds false tones above the range of the original. With HQ, F3 games are within 0.2 dB of the board up to 12 kHz.

It costs speed, mostly in old games that are very fast anyway. Of seven heavy games, the slowest was Racing Jam DX with about 245%. The sound comes a few milliseconds later. To go back: *Audio Effects > Resampler > Type* in MAME's menu.

## Credits

- MAME: MAMEdev and contributors, https://www.mamedev.org
- TrickoUK: https://github.com/TrickoUK/mame
- aderumier: https://github.com/aderumier/mame
- QuietClubGames (ReBuriki, ReFury, ReBusters2nd, ReSho64): https://github.com/QuietClubGames
- VecBeamMAME and coinmates

The licences are those of MAME and of each source file.
