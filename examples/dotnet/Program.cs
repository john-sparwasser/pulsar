using System;
using System.IO;
using Pulsar;

const string source = "#amk 4\n#option amk109hotpatch\n#samples { }\n#0 r4";
try
{
    byte[] bytes = Music.Compile(source, 0x238D);
    Console.WriteLine($"{bytes.Length} bytes");
    return bytes.Length == 35 ? 0 : 1;
}
catch (InvalidDataException error)
{
    Console.Error.WriteLine(error.Message);
    return 1;
}
