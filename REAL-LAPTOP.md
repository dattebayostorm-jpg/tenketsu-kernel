# Booting Tenketsu Kernel on a real laptop (first test)

This is the first real-hardware test. Until now Tenketsu Kernel has only run in a virtual machine (QEMU).
Expect surprises: a black screen, a freeze, or a missing device are all normal for a first boot. None of them can
hurt the laptop. Just hold the power button to turn it off.

## Why it is safe for your files

- The NVMe and SATA drivers are **read-only**: the code has no write command for them at all.
- The old ATA driver only formats a disk that is completely blank. It refuses any disk with a partition table.
- Tenketsu runs from the USB stick and changes nothing on the laptop's SSD.
- The one firmware setting you change (Secure Boot) you can switch back afterwards.

## What you need

- A USB stick of any size. **Everything on it will be erased.**
- `tenketsu-usb.zip` from the `latest` release of this repository.
- A USB mouse is helpful: the touchpad (I2C) has no driver yet. The built-in keyboard should work.
- No internet inside Tenketsu: there is no Wi-Fi driver yet. Ethernet works only with Intel cards.

## Steps (the person who owns the laptop does steps 1 to 3 themselves)

1. **BitLocker key first.** If Windows uses BitLocker (device encryption), save the recovery key before
   touching any firmware setting. Go to aka.ms/myrecoverykey, or in Windows: Settings > Privacy & security >
   Device encryption. Changing Secure Boot can make Windows ask for this key on the next start.
2. **Secure Boot off.** Tenketsu Boot is not signed by Microsoft, so Secure Boot blocks it. Restart and press
   **F2** (Alienware/Dell) to open the firmware setup. Under *Boot Configuration* or *Secure Boot*, turn
   Secure Boot **off**, then save and exit.
3. **Make the USB stick.** In Windows, right-click the stick > Format > File system **FAT32** > Start.
   Unzip `tenketsu-usb.zip` onto it, so the stick has exactly these two files:
   - `EFI\BOOT\BOOTX64.EFI` (Tenketsu Boot)
   - `tenketsu\kernel.elf` (the kernel)
4. **Boot it.** Restart and press **F12** (the one-time boot menu on Dell/Alienware). Pick the USB stick under
   *UEFI boot*.
5. **What you should see:**
   - "Tenketsu Boot", then a line with the screen size, then the Tenketsu splash and the lock screen.
   - Open the Terminal and type these commands. Take a **photo of the screen** after each one:
     `memmap`, `cpus`, `nvme`, `sata`, `lsusb`, `sound`, `mic`, `acpi`.
   - New: Tenketsu saves a **boot log** to the stick by itself: `tenketsu\bootlog.txt`. It has the CPU, memory,
     screen size, USB devices and a list of every chip in the laptop (PCI) with the driver Tenketsu has for it
     ("NO DRIVER YET" marks what to build next: touchpad bus, Wi-Fi, Ethernet...). It is saved at boot, again when
     you sign in, whenever you type `savelog` in the terminal, and on a crash. `hwinfo` shows the same list on screen.
     It only ever writes this one file, and only on a stick that has `tenketsu\kernel.elf` on it.
6. **Turn it off:** type `poweroff` in the terminal. If that does not work, hold the power button for 10 seconds.
7. **Afterwards:** turn Secure Boot back **on** (F2) if you want it on for Windows.

## If something goes wrong

| What you see | What it means |
|---|---|
| The USB stick is not in the F12 menu | It is not FAT32, or the files are not in the right folders. |
| "Secure Boot violation" | Secure Boot is still on (step 2). |
| Tenketsu Boot halts with a message | Take a photo: the message names the problem. |
| Black screen after Tenketsu Boot | The kernel stopped early. Take a photo and tell us. |
| Windows asks for a BitLocker key | Enter the key you saved in step 1. Nothing is broken. |

Afterwards, put the stick back into Windows and send `tenketsu\bootlog.txt` (plus photos if the screen showed an error).
The log tells us exactly which driver to build next.
