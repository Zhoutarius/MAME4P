#!/bin/zsh
# Makes the release folder from the finished build: MAME4P.app with everything it needs inside, and the licences.
# usage: ./package-mac.sh folder icon.icns   (the folder must not exist yet)
setopt err_exit no_unset pipe_fail
[[ $# == 2 ]] || { print -u2 "usage: $0 folder icon.icns"; exit 1 }
out=${1:A} icon=${2:A}
cd "${0:A:h}"
[[ ! -e $out ]] || { print -u2 "$out exists already"; exit 1 }
[[ -x mame4p && -f $icon ]] || { print -u2 "mame4p or the icon is missing"; exit 1 }

app=$out/MAME4P.app/Contents
mkdir -p $app/MacOS $app/Resources $app/Frameworks
cp mame4p $app/MacOS/mame4p
strip -S $app/MacOS/mame4p 2>/dev/null # debug entries contain the build folder, and with it the user name
cp $icon $app/Resources/MAME4P.icns
for d in artwork bgfx ctrlr hash keymaps language plugins samples; do
	rsync -a --exclude .DS_Store --exclude '*.po' --exclude '*.sh' $d $app/Resources/
done

# SDL comes from Homebrew here, which other people don't have
sdl=$(otool -L mame4p | awk '/libSDL3/ { print $1 }')
cp -L $sdl $app/Frameworks/libSDL3.0.dylib
chmod u+w $app/Frameworks/libSDL3.0.dylib
install_name_tool -id @rpath/libSDL3.0.dylib $app/Frameworks/libSDL3.0.dylib 2>/dev/null
install_name_tool -change $sdl @executable_path/../Frameworks/libSDL3.0.dylib -delete_rpath /opt/homebrew/lib $app/MacOS/mame4p 2>/dev/null

mkdir -p $out/Licences
cp COPYING $out/Licences/MAME.txt
cp -R docs/legal $out/Licences/legal
cp ${sdl:h:h}/LICENSE.txt $out/Licences/SDL3.txt
for d in 3rdparty/aes*; do cp $d/LICENSE $out/Licences/${d:t}.txt; done

minos=$(otool -l mame4p | awk '/minos/ { print $2; exit }')
cat > $app/Info.plist <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleDevelopmentRegion</key><string>en</string>
	<key>CFBundleExecutable</key><string>mame4p</string>
	<key>CFBundleIconFile</key><string>MAME4P</string>
	<key>CFBundleIdentifier</key><string>mame4p.MAME4P</string>
	<key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
	<key>CFBundleName</key><string>MAME4P</string>
	<key>CFBundleDisplayName</key><string>MAME4P</string>
	<key>CFBundlePackageType</key><string>APPL</string>
	<key>CFBundleShortVersionString</key><string>1.2</string>
	<key>CFBundleVersion</key><string>1.2</string>
	<key>LSApplicationCategoryType</key><string>public.app-category.arcade-games</string>
	<key>LSMinimumSystemVersion</key><string>$minos</string>
	<key>LSSupportsGameMode</key><true/>
	<key>NSHighResolutionCapable</key><true/>
	<key>NSHumanReadableCopyright</key><string>Copyright MAMEdev and Contributors</string>
	<key>NSLocalNetworkUsageDescription</key><string>MAME4P uses the local network to play with others and to link cabinets.</string>
	<key>NSMicrophoneUsageDescription</key><string>Some emulated machines have a microphone or a sound input.</string>
</dict>
</plist>
P
plutil -lint -s $app/Info.plist

codesign --force --sign - $app/Frameworks/libSDL3.0.dylib
codesign --force --sign - $out/MAME4P.app
codesign --verify --deep --strict $out/MAME4P.app
print "made $out"
