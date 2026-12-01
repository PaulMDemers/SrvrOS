DefinitionBlock ("", "SSDT", 2, "SRVROS", "PNOTTEST", 1)
{
    Device (PNCP)
    {
        Name (_HID, "ACPI0007")
    }

    Method (PNTX, 0, Serialized)
    {
        Notify (PNCP, 0x80)
        Sleep (100)
        Notify (PNCP, 0x81)
    }

    Method (PWAK, 0, NotSerialized)
    {
        PNTX ()
    }
}
