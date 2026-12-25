<#
Builds Vertigo for Android: build\android\Vertigo.apk. See BUILD.TXT.

  android\build.ps1                 for phones, tablets and the emulator
  android\build.ps1 -Install        and installs it on the connected device
  android\build.ps1 -Configuration Debug
                                    can be debugged, and stops at undefined behavior

Needs the Android SDK (build tools and one platform), the NDK and a JDK. They
are looked for in the usual places, or name them with the parameters. There is
no Gradle, as only these tools take part:

  NDK        C sources       -> libvertigo.so
  javac, d8  the activity    -> classes.dex
  aapt2      manifest, icon, data files -> the package
  zipalign, apksigner        -> a package that can be installed
#>
param(
  [ValidateSet('Release', 'Debug')] [string] $Configuration = 'Release',
  [switch] $Install,
  [string] $Sdk = $env:ANDROID_HOME,
  [string] $Ndk = $env:ANDROID_NDK_HOME,
  [string] $Jdk = $env:JAVA_HOME
)

$ErrorActionPreference = 'Stop'
$root  = Split-Path $PSScriptRoot
$build = "$root\build\android"
$debug = $Configuration -eq 'Debug'

# ---------- Tools ----------

$sdkRoots = @($Sdk, $env:ANDROID_SDK_ROOT, "$env:LOCALAPPDATA\Android\Sdk",
              "${env:ProgramFiles(x86)}\Android\android-sdk", 'C:\Android\sdk', 'D:\Dev\Android\sdk') |
            Where-Object { $_ -and (Test-Path $_) } | Select-Object -Unique

# The newest of what the pattern finds in the first SDK that has it
function Find-Newest([string[]] $roots, [string] $pattern, [string] $probe) {
  foreach ($r in $roots) {
    $found = Get-ChildItem "$r\$pattern" -Directory -ErrorAction SilentlyContinue |
             Where-Object { Test-Path "$($_.FullName)\$probe" } |
             Sort-Object { [regex]::Replace($_.Name, '\d+', { param($m) $m.Value.PadLeft(12, '0') }) } |
             Select-Object -Last 1
    if ($found) { return $found.FullName }
  }
}

function Assert-Found($path, [string] $what) {
  if (-not $path) { throw "$what was not found. Install it, or name its directory: see the start of android\build.ps1." }
}

$tools    = Find-Newest $sdkRoots 'build-tools\*' 'aapt2.exe'
$platform = Find-Newest $sdkRoots 'platforms\android-*' 'android.jar'
$adb      = $sdkRoots | ForEach-Object { "$_\platform-tools\adb.exe" } | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $Ndk) { $Ndk = Find-Newest $sdkRoots 'ndk\*' 'ndk-build.cmd' }
if (-not $Jdk) {
  $Jdk = Find-Newest @("$env:ProgramFiles\Android\openjdk", "$env:ProgramFiles\Android", "$env:ProgramFiles\Microsoft",
                       "$env:ProgramFiles\Eclipse Adoptium", "$env:ProgramFiles\Java") '*' 'bin\javac.exe'
}
Assert-Found $tools    'The Android SDK (build tools)'
Assert-Found $platform 'The Android SDK (a platform)'
Assert-Found $Ndk      'The Android NDK'
Assert-Found $Jdk      'A Java development kit'
Write-Host "SDK $tools`n    $platform`nNDK $Ndk`nJDK $Jdk"

# The program and its options. This has no param(), as PowerShell would take "-P" for a parameter.
function Invoke-Tool {
  $program, $options = $args
  # Only the exit code tells an error. javac and others also use stderr for remarks.
  $ErrorActionPreference = 'Continue'
  & $program @options
  if ($LASTEXITCODE -ne 0) { throw "$(Split-Path $program -Leaf) failed with exit code $LASTEXITCODE" }
}

function New-EmptyDirectory([string] $path) {
  if (Test-Path $path) { Remove-Item $path -Recurse -Force }
  New-Item -ItemType Directory $path | Out-Null
}

# ---------- Native code ----------

$native = "$build\$Configuration"
$ndkOptions = @(
  "NDK_PROJECT_PATH=$root\android", "APP_BUILD_SCRIPT=$root\android\jni\Android.mk",
  "NDK_APPLICATION_MK=$root\android\jni\Application.mk",
  "NDK_OUT=$native\obj", "NDK_LIBS_OUT=$native\package\lib", "-j$env:NUMBER_OF_PROCESSORS")
if ($debug) { $ndkOptions += 'NDK_DEBUG=1', 'VERTIGO_CHECKS=1' }
New-Item -ItemType Directory -Force "$native\package" | Out-Null
Invoke-Tool "$Ndk\ndk-build.cmd" @ndkOptions

# ---------- Activity ----------

New-EmptyDirectory "$native\classes"
Invoke-Tool "$Jdk\bin\javac.exe" -encoding UTF-8 --release 11 '-Xlint:-options' -classpath "$platform\android.jar" `
  -d "$native\classes" "$root\android\java\vertigo\flightsim\VertigoActivity.java"
$classes = @(Get-ChildItem "$native\classes" -Recurse -Filter *.class | ForEach-Object { $_.FullName })
Invoke-Tool "$Jdk\bin\java.exe" -cp "$tools\lib\d8.jar" com.android.tools.r8.D8 "--$($Configuration.ToLower())" `
  --min-api 26 --lib "$platform\android.jar" --output "$native\package" @classes

# ---------- Package ----------

$flags = @()
if ($debug) { $flags += '--debug-mode' }
Invoke-Tool "$tools\aapt2.exe" compile --dir "$root\android\res" -o "$native\resources.zip"
Invoke-Tool "$tools\aapt2.exe" link -I "$platform\android.jar" --manifest "$root\android\AndroidManifest.xml" `
  -o "$native\unaligned.apk" @flags "$native\resources.zip"

# The files that the game reads. aapt2 could add them too, but on Windows it writes
# names such as "sound\crash.wav", which Android does not find.
New-EmptyDirectory "$native\data"
foreach ($file in 'fonts.dat', 'naca0012.dat', 'ybstars.dat', 'objects\objects.dat', 'objects\objects.pos',
                  'vertigo.txt', 'keys.txt', 'touch.txt', 'license.txt') {
  New-Item -ItemType Directory -Force (Split-Path "$native\data\assets\$file") | Out-Null
  Copy-Item "$root\VERTIGO\$file" "$native\data\assets\$file"
}
Copy-Item "$root\VERTIGO\sound" "$native\data\assets\sound" -Recurse
Invoke-Tool "$Jdk\bin\jar.exe" --update --file "$native\unaligned.apk" --no-manifest -C "$native\data" assets

# Android maps the library straight from the package. For that, it must not be
# compressed, and has to begin at a multiple of the page size, which may be 16 KB.
Invoke-Tool "$Jdk\bin\jar.exe" --update --file "$native\unaligned.apk" --no-manifest --no-compress -C "$native\package" .
Invoke-Tool "$tools\zipalign.exe" -f -P 16 4 "$native\unaligned.apk" "$native\unsigned.apk"

# The same key as Android Studio uses. An update has to be signed with the key of
# the version it replaces, so do not delete it.
$key = "$env:USERPROFILE\.android\debug.keystore"
if (-not (Test-Path $key)) {
  New-Item -ItemType Directory -Force (Split-Path $key) | Out-Null
  Invoke-Tool "$Jdk\bin\keytool.exe" -genkeypair -keystore $key -storepass android -keypass android `
    -alias androiddebugkey -dname 'CN=Android Debug,O=Android,C=US' -keyalg RSA -keysize 2048 -validity 10950
}
$apk = if ($debug) { "$build\Vertigo-debug.apk" } else { "$build\Vertigo.apk" }
Invoke-Tool "$Jdk\bin\java.exe" -jar "$tools\lib\apksigner.jar" sign --ks $key --ks-pass pass:android `
  --key-pass pass:android --ks-key-alias androiddebugkey --v4-signing-enabled false --out $apk "$native\unsigned.apk"
Write-Host ("{0}  {1:n1} MB" -f $apk, ((Get-Item $apk).Length / 1MB))

if ($Install) {
  Assert-Found $adb 'adb'
  Invoke-Tool $adb install -r $apk
}
