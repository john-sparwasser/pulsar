using System;
using System.IO;
using AmkNext;

var bytes = Music.Compile("#amk 2\n#0 c4");
if (Convert.ToHexString(bytes) != "9323FF008D23A3230000000000000000000000000000F408FA0400307FA400")
    throw new Exception("C# output differs");
try
{
    Music.Compile("#amk 2\n#0 [");
    throw new Exception("Missing diagnostic");
}
catch (InvalidDataException e) when (e.Message.Contains("2:")) { }
