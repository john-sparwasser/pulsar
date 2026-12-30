using System;
using System.IO;
using System.Runtime.InteropServices;
using Pulsar;

if (args.Length != 0 && args[0] == "--packaged")
{
    string file = OperatingSystem.IsWindows() ? "pulsar_native.dll" :
        OperatingSystem.IsMacOS() ? "libpulsar_native.dylib" : "libpulsar_native.so";
    NativeLibrary.SetDllImportResolver(typeof(Music).Assembly, (name, _, _) =>
        name == "pulsar_native" ? NativeLibrary.Load(Path.GetFullPath(file)) : IntPtr.Zero);
}
var dry = Music.Compile("#amk 4\n#option amk109hotpatch\n#0 $FA $04 $80 r4");
if (Convert.ToHexString(dry, 22, 9) != "FA0480FA0601FA7F01")
    throw new Exception("Packaged compiler lost the dry hotpatch prologue");

var bytes = Music.Compile("#amk 2\n#0 c4");
if (Convert.ToHexString(bytes) != "9323FF008D23A3230000000000000000000000000000F408FA0400307FA400")
    throw new Exception("C# output differs");
try
{
    Music.Compile("#amk 2\n#0 [");
    throw new Exception("Missing diagnostic");
}
catch (InvalidDataException e) when (e.Message.Contains("2:")) { }
