# Code signing policy

> **Status:** CATui has applied for code signing, but Windows releases are not signed yet. A release is signed only if its notes say so.

Free code signing provided by [SignPath.io](https://signpath.io), certificate by [SignPath Foundation](https://signpath.org).

## Team roles

| Role | Members |
|---|---|
| Committers and reviewers | [arthiee4](https://github.com/arthiee4) |
| Approvers | [arthiee4](https://github.com/arthiee4) |

Contributions from anyone else are reviewed before they are merged. An approver manually approves every signature. All members use two-factor authentication on GitHub and SignPath.

## Signed files

Only these files are signed:

- `catui.exe`
- `catui_media.exe`
- `catui_party.exe`

They are built from the release tag of this repository by [GitHub Actions](../.github/workflows/release.yml), never on a personal computer. Windows shows SignPath Foundation as the publisher because the certificate belongs to them.

The package also includes an unmodified copy of Python from [python.org](https://www.python.org). Emulators and cores from the store belong to their own projects. They are not included in the package or signed by CATui.

## Privacy

See the [privacy policy](privacy.md) for what CATui sends, who receives it and how to turn it off.

## Uninstalling

CATui for Windows is portable. To remove it, delete its folder.

Your data is stored separately, in `%APPDATA%\catui` and `%LOCALAPPDATA%\catui`. **The second folder contains your saves.**

## Reporting a problem

Open an [issue](https://github.com/catui-plataform/catui/issues). If a signed file behaves in an unexpected or harmful way, also contact SignPath at support@signpath.io.

## Release process

For maintainers:

1. Update the version in `project(CATui VERSION ...)` in `CMakeLists.txt`. The build shown in the app is its first number: build 1 until 2.0.0.
2. Create and push the tag:

   ```bash
   git tag v1.0.0 && git push origin v1.0.0
   ```

3. GitHub Actions builds the Windows, Linux and Android packages, signs the Android one, tests the Linux one on several distributions and requests a signature for the Windows one from SignPath. Approve it there within 50 minutes.
4. Review the draft release on GitHub and publish it. If SignPath is not configured, the name of the Windows file includes `unsigned`.

Publishing the release is what offers it to everyone: CATui finds the highest version by itself ([Updates](architecture.md#updates)). Do not rename its files, and mark it as a pre-release if it should not be offered. The repository must be public.

### Configuring the Android key

Android only installs an update signed with the same key as the installed version. **If the key is lost, everyone has to uninstall CATui, and its data goes with it.** Keep a copy of the file and its password outside the computer and outside GitHub.

1. Create the key, once. It asks for a password:

   ```bash
   keytool -genkeypair -keystore ~/catui-release.keystore -alias catui -keyalg RSA -keysize 4096 -validity 20000 -dname "CN=CATui"
   ```

2. Add it to the secrets of the repository. The second command asks for the password:

   ```bash
   base64 -w0 ~/catui-release.keystore | gh secret set ANDROID_KEYSTORE
   gh secret set ANDROID_KEYSTORE_PASSWORD
   ```

Without them the Android job of a release fails and there is no draft. Manual runs do not need them: their package is signed with a key made for that run, so it cannot update an installed CATui. Neither can it replace a local build, which is signed with the debug key of that computer.

### Configuring SignPath

After the project is accepted:

- On SignPath, create a project named `catui` with [this artifact configuration](../platforms/windows/signpath.xml), a signing policy named `release-signing`, and GitHub.com as the trusted build system.
- On GitHub, add the variable `SIGNPATH_ORGANIZATION_ID` and the secret `SIGNPATH_API_TOKEN` to the repository settings.
