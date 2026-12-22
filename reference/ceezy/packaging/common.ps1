# =============================================================================
#  Shared configuration for the Windows packaging scripts (PowerShell mirror of
#  packaging/common.sh).
#
#  The product naming is read straight from the project configuration block in
#  CMakeLists.txt, so CMake stays the single source of truth: renaming a plugin
#  there automatically updates every package.
#  Every value can still be overridden from the environment.
# =============================================================================

$PackagingDir = Split-Path -Parent $PSCommandPath
$ProjectRoot  = (Resolve-Path (Join-Path $PackagingDir "..")).Path
$ProjectLock  = Join-Path $ProjectRoot "yup.lock"

if (-not (Test-Path $ProjectLock)) {
    throw "$ProjectLock is missing: run 'yup sync'"
}

$Lock = Get-Content $ProjectLock -Raw | ConvertFrom-Json

# Read a value of the project from yup.lock, which `yup sync` writes from
# yup.yaml, letting the environment variable of the first argument win.
function Get-ProjectValue([string]$Name, [string]$Section, [string]$Key) {
    $override = [Environment]::GetEnvironmentVariable($Name)
    if (-not [string]::IsNullOrEmpty($override)) { return $override }

    $value = $Lock.$Section.$Key
    if ([string]::IsNullOrEmpty($value)) {
        throw "Could not read '$Section.$Key' from $ProjectLock"
    }
    return $value
}

# The internal project name (see PROJECT_NAME in CMakeLists.txt).
$ProjectName = Get-ProjectValue "PROJECT_NAME" "project" "name"

# The user-facing product name (see PRODUCT_NAME in CMakeLists.txt). It names
# the installer that bundles the application and the plugin.
$ProductName = Get-ProjectValue "PRODUCT_NAME" "custom" "productName"

# Short descriptive text for the product (see PRODUCT_DESCRIPTION).
$ProductDescription = Get-ProjectValue "PRODUCT_DESCRIPTION" "project" "description"

# The vendor / author (see COMPANY_NAME in CMakeLists.txt).
$CompanyName = Get-ProjectValue "COMPANY_NAME" "project" "company"

# The reverse-domain bundle identifier of the product (see BUNDLE_ID).
$BundleId = Get-ProjectValue "BUNDLE_ID" "project" "bundleId"

# Website / support URL (see PRODUCT_URL in CMakeLists.txt).
$ProductUrl = Get-ProjectValue "PRODUCT_URL" "project" "url"

# Contact e-mail (see PRODUCT_EMAIL in CMakeLists.txt).
$ProductEmail = Get-ProjectValue "PRODUCT_EMAIL" "project" "email"

# The name of the standalone application executable (see APP_PRODUCT_NAME).
$AppProductName = Get-ProjectValue "APP_PRODUCT_NAME" "app" "name"

# The name of the plugin, also the name of its standalone executable (see
# PLUGIN_PRODUCT_NAME).
$PluginProductName = Get-ProjectValue "PLUGIN_PRODUCT_NAME" "plugin" "name"

# Short descriptive text for the plugin (see PLUGIN_DESCRIPTION).
$PluginDescription = Get-ProjectValue "PLUGIN_DESCRIPTION" "plugin" "description"

# Unique Inno Setup AppId (see INSTALLER_GUID in CMakeLists.txt).
$InstallerGuid = Get-ProjectValue "INSTALLER_GUID" "custom" "installerGuid"

# Version string of the project.
$Version = $Lock.project.version

# A filesystem-friendly product slug (no spaces), naming the installer like the
# packages of every other platform.
$ProductSlug = $ProductName -replace ' ', '-'

# Read a boolean option (BUILD_APP, BUILD_PLUGIN, ...) from the CMake cache of a
# build directory, so the scripts skip what the build switched off instead of
# looking for it. True when the option is ON, and also when the cache or the
# entry is missing: an unknown build is searched for everything.
function Test-BuildOption([string]$BuildDir, [string]$Name) {
    $cache = Join-Path $BuildDir "CMakeCache.txt"
    if (-not (Test-Path $cache)) { return $true }

    $match = Select-String -Path $cache -Pattern "^$([regex]::Escape($Name)):[A-Z]+=(.*)$" | Select-Object -First 1
    if ($null -eq $match) { return $true }

    return @("OFF", "0", "NO", "FALSE", "N") -notcontains $match.Matches[0].Groups[1].Value.Trim().ToUpperInvariant()
}

# Output directory for the finished installers.
$DistDir = if ($env:DIST_DIR) { $env:DIST_DIR } else { Join-Path $ProjectRoot "dist" }
