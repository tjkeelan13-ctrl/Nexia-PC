// Activate the exact smoke-test application and preserve the platform error.
using System;
using System.Runtime.InteropServices;

public static class NativeBrowserActivation
{
    [ComImport, Guid("2E941141-7F97-4756-BA1D-9DECDE894A3D"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IApplicationActivationManager
    {
        [PreserveSig]
        int ActivateApplication([MarshalAs(UnmanagedType.LPWStr)] string userModelId,
            [MarshalAs(UnmanagedType.LPWStr)] string arguments, uint options, out uint processId);
    }

    public static uint Launch(string id)
    {
        Type managerType = Type.GetTypeFromCLSID(new Guid("45BA127D-10A8-46EA-8AB7-56EA9078943C"), true);
        var manager = (IApplicationActivationManager)Activator.CreateInstance(managerType);
        try {
            uint pid;
            Marshal.ThrowExceptionForHR(manager.ActivateApplication(id, null, 0, out pid));
            return pid;
        } finally {
            Marshal.FinalReleaseComObject(manager);
        }
    }
}
