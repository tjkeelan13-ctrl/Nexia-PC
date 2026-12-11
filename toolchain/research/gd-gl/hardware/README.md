# Nexia PC OpenGL Test for Series X Developer Mode

Deploy the signed x64 `Nexia-PC-OpenGL-Test-*.msix` through Xbox Device Portal. The matching `.cer` is the public test certificate. If Device Portal asks for a dependency, select the accompanying `Microsoft.VCLibs.x64.14.00.appx`. Microsoft lists this signed retail framework for unmodified distribution with sideloaded UWP apps. [Microsoft redistribution list](https://learn.microsoft.com/en-us/visualstudio/releases/2022/redistribution)

The probe installs alongside Nexia PC under a separate identity and uses its own local storage. It requires no Steam sign-in or game files.

Launch **Nexia PC OpenGL Test** from Dev Home. The app checks a desktop GLSL shader, creates a WGL context and checks a blue frame with a small green rectangle. The native result dialog displays the outcome or the failed stage. Use the controller to close it. Device Portal also exposes the receipt in this test app's `LocalState/softpipe-result.txt`. A pass applies to this software renderer and test scene on that device. Geometry Dash gameplay, hardware-accelerated rendering and frame rate require separate measurements.

The download includes the original Mesa 24.3.4 source archive with its per-file copyright notices, and the Nexia PC source archive containing its Greenhouse history attribution, the Mesa build scripts and patches, and the synthetic test. The MSIX includes the repository license, Mesa's license summary and its distributed license texts in `Notices/`. The package has a fresh Developer Mode test certificate for each build. `SOURCE-COMMIT.txt` identifies the revision and `SHA256SUMS.txt` covers the download files.
