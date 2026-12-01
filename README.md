# Arduino-UNO-STUDIO
SrBinOS Arduino UNO Studio
SrBinOS Arduino UNO Studio je nativna grafička aplikacija i USB-Serial komunikacioni sistem za SrBinOS, razvijena za direktno programiranje, kontrolu pinova i rad sa trajnom EEPROM memorijom Arduino UNO (ATmega328P / CH340) mikrokontrolera.

<img width="958" height="522" alt="studio" src="https://github.com/user-attachments/assets/f01aaa86-b623-426f-b09a-29d9c96f4de7" />

========================================================================
# GLAVNE MOGUĆNOSTI

• Nativni USB-Serial drajver (usbch340): Direktna komunikacija sa CH340/CH341 čipom preko SrBinOS chardev interfejsa.
• Ugrađeni STK500v1 programator (Flešer):
	• Flešovanje ugrađenog višenamenskog firmvera jednim klikom (Ctrl-B).
	• Parsiranje i flešovanje bilo kog standardnog Intel .HEX fajla direktno iz editora (Ctrl-H).
• Trajno skladištenje u EEPROM memoriji (1 KB):
	• Slanje višelinijskog teksta iz editora u fizički EEPROM ATmega328P čipa (Ctrl-U), uz vizuelni prikaz napretka.
	• Čitanje sačuvanog teksta iz EEPROM-a nazad u editor (Ctrl-R) — podaci ostaju sačuvani i nakon potpunog prekida napajanja.
• Grafička kontrola digitalnih izlaza (D2 - D13):
	• Kontrola 12 digitalnih pinova u realnom vremenu klikom miša (HIGH 5V / LOW 0V), uključujući ugrađenu LED diodu na pinu D13.
• Očitavanje analognih ulaza (A0 - A3):
	• Čitanje 10-bitnih ADC vrednosti (0-1023) sa grafičkim prikazom na progress indikatorima.

========================================================================
# UPUTSTVO ZA RAD

1. Priprema i flešovanje Arduino UNO pločice
• Povežite Arduino UNO putem USB kabla.
• Pokrenite SrBinOS Arduino UNO Studio (statusna linija na dnu potvrđuje da je uređaj prijavljen na sistem).
• Pritisnite Ctrl-B (ili izaberite UNO -> Flešuj EEPROM firmver) kako biste u mikrokontroler upisali ugrađeni SrBinOS firmver.
Napomena: Ovaj korak je potrebno uraditi samo jednom (osim ako u međuvremenu ne flešujete drugi .HEX program).
2. Rad sa trajnom EEPROM memorijom (Levi panel - Editor)
• Upis teksta u Arduino (Ctrl-U): Otkucajte proizvoljan tekst (jedan ili više redova, do 1000 bajtova) u levom editoru i pritisnite Ctrl-U (ili UNO -> Upiši). Donji progress bar prati upis, a po završetku LED dioda na Arduinu kratko blicne.
• Čitanje teksta sa Arduina (Ctrl-R): Pritisnite Ctrl-R (ili UNO -> Pročitaj) da učitate sačuvani sadržaj iz EEPROM memorije direktno u editor. Podaci ostaju trajno sačuvani u mikrokontroleru čak i kada isključite USB kabl.
• Rad sa fajlovima na disku:
Ctrl-O - Otvaranje fajla sa diska (npr. .txt ili .hex).
Ctrl-S - Čuvanje sadržaja editora na disk.
3. Flešovanje sopstvenog .HEX programa
• Otvorite kompajlirani Intel .HEX fajl u editoru putem Ctrl-O (Fajl -> Otvori).
• Pritisnite Ctrl-H (ili UNO -> Flešuj .HEX iz editora).
• Aplikacija automatski resetuje Arduino putem DTR signala, ulazi u Optiboot bootloader na 115200 baud i upisuje program u Flash memoriju.
4. Kontrola pinova i senzora (Desni panel - GPIO & ADC)
• Digitalni izlazi (D2 - D13): Kliknite mišem na bilo koje dugme (D2 do D13) da promenite stanje pina između OFF (0V) i ON (5V). Za brzi test bez dodatnih komponenti kliknite na D13: OFF — ugrađena LED lampica L na samoj Arduino pločici će zasvetleti.
• Analogni ulazi (A0 - A3): Kliknite na dugme Osvezi senzore (Ctrl-G) (ili pritisnite Ctrl-G) da očitate trenutne napone sa analognih pinova A0-A3 (0 = 0V, 1023 = 5V).

========================================================================
# PREGLED PREČICA NA TASTATURI

Ctrl-B  - Flešovanje ugrađenog SrBinOS firmvera (EEPROM + GPIO + ADC)
Ctrl-H  - Flešovanje Intel .HEX fajla otvorenog u editoru
Ctrl-U  - Upis teksta iz editora u trajnu EEPROM memoriju Arduina
Ctrl-R  - Čitanje sačuvanog teksta iz EEPROM memorije Arduina
Ctrl-G  - Očitavanje analognih senzora (A0 - A3)
Ctrl-O  - Otvaranje fajla sa diska
Ctrl-S  - Čuvanje fajla na disk
Ctrl-Q  - Izlaz iz aplikacije
F1      - Prikaz uputstva u aplikaciji

========================================================================
# POKRETANJE U QEMU OKRUŽENJU (LINUX HOST)

Da bi QEMU imao ekskluzivan pristup CH340 USB uređaju (1a86:7523), potrebno je osloboditi uređaj od Linux ch341 drajvera pre pokretanja virtualne mašine:
sudo modprobe -r ch341 && sudo chmod 666 $(lsusb | awk '/1a86:7523/{gsub(":","",$4); printf "/dev/bus/usb/%s/%s",$2,$4}')
Zatim pokrenuti QEMU sa USB passthrough parametrom:
-device usb-host,bus=usb-bus.0,vendorid=0x1a86,productid=0x7523
