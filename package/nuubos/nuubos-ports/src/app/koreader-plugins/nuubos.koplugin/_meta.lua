-- nuubOS plugin for KOReader (GPL-3.0+, nuubos-ports): its name in the
-- profile's nuubOS language (KOReader's own catalogs do not have it).
local names = {
    en = "Reading progress on the LED ring",
    cs = "Postup čtení na LED kroužku",
    da = "Læsefremskridt på LED-ringen",
    de = "Lesefortschritt auf dem LED-Ring",
    el = "Πρόοδος ανάγνωσης στον δακτύλιο LED",
    es = "Progreso de lectura en el anillo LED",
    ["es-419"] = "Progreso de lectura en el anillo LED",
    fi = "Lukuedistyminen LED-renkaassa",
    fr = "Progression de lecture sur l'anneau LED",
    hi = "LED रिंग पर पढ़ने की प्रगति",
    hu = "Olvasási előrehaladás a LED-gyűrűn",
    id = "Progres membaca di cincin LED",
    it = "Avanzamento della lettura sull'anello LED",
    ja = "LEDリングに読書の進み具合を表示",
    ko = "LED 링에 읽기 진행률 표시",
    nb = "Lesefremdrift på LED-ringen",
    nl = "Leesvoortgang op de ledring",
    pl = "Postęp czytania na pierścieniu LED",
    ["pt-br"] = "Progresso da leitura no anel de LED",
    pt = "Progresso da leitura no anel LED",
    ro = "Progresul lecturii pe inelul LED",
    ru = "Прогресс чтения на светодиодном кольце",
    sv = "Läsframsteg på LED-ringen",
    th = "ความคืบหน้าการอ่านบนวงแหวน LED",
    tr = "LED halkada okuma ilerlemesi",
    uk = "Поступ читання на світлодіодному кільці",
    vi = "Tiến độ đọc trên vòng LED",
    ["zh-cn"] = "在 LED 灯环上显示阅读进度",
    ["zh-tw"] = "在 LED 燈環上顯示閱讀進度",
}
local name = names[os.getenv("NUUBOS_LANGUAGE") or "en"] or names.en
return {
    name = "nuubos",
    fullname = name,
    description = name,
}
