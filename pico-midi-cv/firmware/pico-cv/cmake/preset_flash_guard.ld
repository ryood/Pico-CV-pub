/* E10対策用の1セクタと、その後のPRESET／SETTINGSを予約する。 */
ASSERT(__flash_binary_end <= 0x103FB000, "Firmware overlaps reserved flash")
