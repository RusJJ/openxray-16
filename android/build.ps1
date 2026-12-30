param($Sdk = 'D:\AndroidSDK', $Jdk = 'Y:\JDK17', [switch]$Emulator)
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
$previous = $env:TEMP, $env:TMP, $env:USERPROFILE, $env:JAVA_TOOL_OPTIONS
try
{
    $build = Join-Path $PSScriptRoot build
    New-Item -ItemType Directory -Force $build | Out-Null
    $abi = if ($Emulator) { "x86_64" } else { "arm64-v8a" }
    $native = if ($Emulator) { "build/x86" } else { "build/arm64" }
    $package = "build/package-$abi"
    $apk = if ($Emulator) { "build/OpenXRay-x86_64.apk" } else { "build/OpenXRay.apk" }
    $manifest = "AndroidManifest.xml"
    New-Item -ItemType Directory -Force $build, "$build/classes16", "$package/lib/$abi" | Out-Null
    $env:TEMP = $env:TMP = $env:USERPROFILE = $build
    $env:JAVA_TOOL_OPTIONS = "-Djava.io.tmpdir=`"$build`" -Duser.home=`"$build`" -XX:-UsePerfData"
    $tools = "$Sdk/build-tools/35.0.0"
    $platform = "$Sdk/platforms/android-35/android.jar"

    function Invoke-BuildTool($tool)
    {
        & $tool @args
        if ($LASTEXITCODE) { throw "$tool failed ($LASTEXITCODE)" }
    }

    $ndk = "$Sdk/ndk/27.2.12479018"
    $cmake = "$Sdk/cmake/3.22.1/bin"
    $strip = "$ndk/toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-strip.exe"

    function Get-NativeSource($url, $directory, $hash)
    {
        $archive = Join-Path $build ([IO.Path]::GetFileName($url))
        if (!(Test-Path $archive))
        {
            Invoke-WebRequest -Uri $url -OutFile $archive
        }
        if ((Get-FileHash $archive).Hash -ne $hash) { throw "Invalid source archive: $archive" }
        if (!(Test-Path "$build/$directory"))
        {
            Invoke-BuildTool "$cmake/cmake.exe" -E chdir $build "$cmake/cmake.exe" -E tar xf $archive
        }
    }

    Get-NativeSource https://www.libsdl.org/release/SDL2-2.32.10.zip SDL2-2.32.10 12B2DC2EB8F2836100A7916B5D394A0C82F1F7E32693F95F98305403AF242F08
    Get-NativeSource https://deb.debian.org/debian/pool/main/l/lzo2/lzo2_2.10.orig.tar.gz lzo-2.10 C0F892943208266F9B6543B3AE308FAB6284C5C90E627931446FB49B4221A072
    Get-NativeSource https://www.lua.org/ftp/lua-5.1.5.tar.gz lua-5.1.5 2640FC56A795F29D28EF15E13C34A47E223960B0240E8CB0A82D9B0738695333
    Get-NativeSource https://downloads.xiph.org/releases/ogg/libogg-1.3.5.tar.gz libogg-1.3.5 0EB4B4B9420A0F51DB142BA3F9C64B333F826532DC0F48C6410AE51F4799B664
    Get-NativeSource https://downloads.xiph.org/releases/vorbis/libvorbis-1.3.7.tar.gz libvorbis-1.3.7 0E982409A9C3FC82EE06E08205B1355E5C6AA4C36BCA58146EF399621B0CE5AB
    Get-NativeSource https://downloads.xiph.org/releases/theora/libtheora-1.1.1.tar.gz libtheora-1.1.1 40952956C47811928D1E7922CDA3BC1F427EB75680C3C37249C91E949054916B
    Get-NativeSource https://openal-soft.org/openal-releases/openal-soft-1.23.1.tar.bz2 openal-soft-1.23.1 796F4B89134C4E57270B7F0D755F0FA3435B90DA437B745160A49BD41C845B21

    Invoke-BuildTool "$cmake/cmake.exe" -S . -B $native -G Ninja "-DCMAKE_MAKE_PROGRAM=$cmake/ninja.exe" `
        "-DCMAKE_TOOLCHAIN_FILE=$ndk/build/cmake/android.toolchain.cmake" "-DANDROID_ABI=$abi" `
        -DANDROID_PLATFORM=android-24 -DCMAKE_BUILD_TYPE=Release
    Invoke-BuildTool "$cmake/ninja.exe" -C $native -j4 main
    Invoke-BuildTool $strip --strip-unneeded -o $package/lib/$abi/libmain.so $native/libmain.so
    Invoke-BuildTool $strip --strip-unneeded -o $package/lib/$abi/libSDL2.so $native/SDL2/libSDL2.so

    New-Item -ItemType Directory -Force build/art/drawable-nodpi | Out-Null
    Copy-Item ../src/xr_3da/splash_oxr.bmp build/art/drawable-nodpi
    Invoke-BuildTool "$tools/aapt.exe" package -f -M $manifest -I $platform -S res -S build/art `
        --auto-add-overlay -m -J build/classes16
    $java = Get-ChildItem build/SDL2-2.32.10/android-project/app/src/main/java -Recurse -Filter *.java
    Invoke-BuildTool "$Jdk/bin/javac.exe" -encoding UTF-8 -source 8 -target 8 `
        -bootclasspath "$platform;$tools/core-lambda-stubs.jar" -d build/classes16 LauncherActivity.java LauncherPanel.java `
        build/classes16/net/rusjj/oxr16/R.java @($java.FullName)
    $classes = Get-ChildItem build/classes16 -Recurse -Filter *.class
    Invoke-BuildTool "$Jdk/bin/java.exe" -cp "$tools/lib/d8.jar" com.android.tools.r8.D8 `
        --min-api 24 --lib $platform --output $package @($classes.FullName)
    New-Item -ItemType Directory -Force $package/assets | Out-Null
    (Get-Content ../res/fsgame.ltx -Raw).Replace('configs\', 'config\') |
        Set-Content $package/assets/fsgame_shoc.ltx -Encoding ascii -NoNewline
    Invoke-BuildTool "$tools/aapt.exe" package -f -M $manifest -I $platform -S res -S build/art --auto-add-overlay -A ../res `
        --ignore-assets '!.git:!.gitattributes:!CMakeLists.txt:!*.tmp:!*~' -F build/raw.apk $package
    Invoke-BuildTool "$tools/zipalign.exe" -f -P 16 4 build/raw.apk build/aligned.apk
    if (!(Test-Path build/debug.p12))
    {
        Invoke-BuildTool "$Jdk/bin/keytool.exe" -genkeypair -keystore build/debug.p12 -storepass android -alias debug -keyalg RSA -keysize 2048 -validity 3650 -dname "CN=Android Debug"
    }
    Invoke-BuildTool "$Jdk/bin/java.exe" -jar "$tools/lib/apksigner.jar" sign --ks build/debug.p12 --ks-pass pass:android --out $apk build/aligned.apk
    Invoke-BuildTool "$Jdk/bin/java.exe" -jar "$tools/lib/apksigner.jar" verify --verbose $apk
}
finally
{
    $env:TEMP, $env:TMP, $env:USERPROFILE, $env:JAVA_TOOL_OPTIONS = $previous
    Pop-Location
}
