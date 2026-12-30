using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

namespace Pulsar;

public static class Music
{
    [DllImport("pulsar_native", EntryPoint = "pulsar_compile", CallingConvention = CallingConvention.Cdecl)]
    private static extern int NativeCompile([MarshalAs(UnmanagedType.LPUTF8Str)] string source,
        int address, [Out] byte[] output, nuint capacity, [Out] byte[] error, nuint errorSize);

    public static byte[] Compile(string source, int address = 0x238D)
    {
        ArgumentNullException.ThrowIfNull(source);
        if (source.Contains('\0')) throw new InvalidDataException("Unexpected NUL byte.");
        var bytes = new byte[65536];
        var error = new byte[1024];
        int size = NativeCompile(source, address, bytes, (nuint)bytes.Length, error, (nuint)error.Length);
        if (size < 0) throw new InvalidDataException(Encoding.UTF8.GetString(error).TrimEnd('\0'));
        return bytes[..size];
    }
}
