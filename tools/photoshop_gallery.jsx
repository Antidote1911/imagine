#target photoshop
// Exécuter dans une session de test vide avec Mire.psd à côté de ce script.
// Chaque mesure repart de la même image RVB 8 bits et des couleurs noir/blanc.
(function () {
    var c = charIDToTypeID;
    var here = File($.fileName).parent;
    var source = File(here.fsName + "/Mire.psd");
    var sandbox = $.getenv("IMAGINE_PS_ISOLE") === "1";
    var output = Folder(sandbox ? "Z:/obs" : here.fsName + "/rendus");
    if (app.documents.length || !source.exists) throw Error("Session vide et Mire.psd nécessaires");
    if (!sandbox && (output.exists || !output.create())) throw Error("Créer une nouvelle série dans un dossier vide");

    // Identifiants de psdfilters.cpp et valeurs initiales de gallery::filters().
    var filters = [
        ["coloredPencil", "ClrP", [["Pncl", 4], ["StrP", 8], ["PprB", 25]]],
        ["cutout", "Ct  ", [["NmbL", 4], ["EdgS", 4], ["EdgF", 2]]],
        ["dryBrush", "DryB", [["BrsS", 2], ["BrsD", 8], ["Txtr", 1]]],
        ["filmGrain", "FlmG", [["Grn ", 4], ["HghA", 0], ["Intn", 10]]],
        ["fresco", "Frsc", [["BrsS", 2], ["BrsD", 8], ["Txtr", 1]]],
        ["neonGlow", "NGlw", [["Sz  ", 5], ["Brgh", 15]]],
        ["paintDaubs", "PntD", [["Sz  ", 8], ["Shrp", 7], ["BrsT", "BrSm"]]],
        ["paletteKnife", "PltK", [["StrS", 25], ["StDt", 3], ["Sftn", 0]]],
        ["plasticWrap", "PlsW", [["HghS", 15], ["Dtl ", 9], ["Smth", 7]]],
        ["posterEdges", "PstE", [["EdgT", 2], ["EdgI", 1], ["Pstr", 2]]],
        ["roughPastels", "RghP", [["StrL", 6], ["StDt", 4], ["TxtT", "TxCa"], ["Scln", 100], ["Rlf ", 20], ["LghD", "LDBt"], ["InvT", false]]],
        ["smudgeStick", "SmdS", [["StrL", 2], ["HghA", 0], ["Intn", 10]]],
        ["sponge", "Spng", [["BrsS", 2], ["Dfnt", 12], ["Smth", 5]]],
        ["underpainting", "Undr", [["BrsS", 6], ["TxtC", 16], ["TxtT", "TxCa"], ["Scln", 100], ["Rlf ", 4], ["LghD", "LDTp"], ["InvT", false]]],
        ["watercolor", "Wtrc", [["BrsD", 9], ["ShdI", 1], ["Txtr", 1]]],
        ["accentedEdges", "AccE", [["EdgW", 2], ["EdgB", 38], ["Smth", 5]]],
        ["angledStrokes", "AngS", [["DrcB", 50], ["StrL", 15], ["Shrp", 3]]],
        ["crosshatch", "Crsh", [["StrL", 9], ["Shrp", 6], ["Strg", 1]]],
        ["darkStrokes", "DrkS", [["Blnc", 5], ["BlcI", 6], ["WhtI", 2]]],
        ["inkOutlines", "InkO", [["StrL", 4], ["DrkI", 20], ["LghI", 10]]],
        ["spatter", "Spt ", [["SprR", 10], ["Smth", 5]]],
        ["sprayedStrokes", "SprS", [["StrL", 12], ["SprR", 7], ["SDir", "SDRD"]]],
        ["sumiE", "Smie", [["StrW", 10], ["StrP", 2], ["Cntr", 16]]],
        ["diffuseGlow", "DfsG", [["Grns", 6], ["GlwA", 10], ["ClrA", 15]]],
        ["glass", "Gls ", [["Dstr", 5], ["Smth", 3], ["TxtT", "TxFr"], ["Scln", 100], ["InvT", false]]],
        ["oceanRipple", "OcnR", [["RplS", 9], ["RplM", 9]]],
        ["basRelief", "BsRl", [["Dtl ", 13], ["Smth", 3], ["LghD", "LDBt"]]],
        ["chalkCharcoal", "ChlC", [["ChrA", 6], ["ChlA", 6], ["StrP", 1]]],
        ["charcoal", "Chrc", [["ChAm", 1], ["Dtl ", 5], ["LgDr", 50]]],
        ["chrome", "Chrm", [["Dtl ", 4], ["Smth", 7]]],
        ["conteCrayon", "CntC", [["FrgL", 11], ["BckL", 7], ["TxtT", "TxCa"], ["Scln", 100], ["Rlf ", 4], ["LghD", "LDTp"], ["InvT", false]]],
        ["graphicPen", "GraP", [["StrL", 15], ["LgDr", 50], ["SDir", "SDRD"]]],
        ["halftonePattern", "HlfS", [["HlSz", 1], ["Cntr", 5], ["ScrT", "ScrD"]]],
        ["notePaper", "NtPr", [["ImgB", 25], ["Grns", 10], ["Rlf ", 11]]],
        ["photocopy", "Phtc", [["Dtl ", 7], ["Drkn", 8]]],
        ["plaster", "Plst", [["ImgB", 20], ["Smth", 2], ["LghP", "LPTp"]]],
        ["reticulation", "Rtcl", [["Dnst", 12], ["BlcL", 40], ["WhtL", 5]]],
        ["stamp", "Stmp", [["LgDr", 25], ["Smth", 5]]],
        ["tornEdges", "TrnE", [["ImgB", 25], ["Smth", 11], ["Cntr", 17]]],
        ["waterPaper", "WtrP", [["FbrL", 15], ["Brgh", 60], ["Cntr", 80]]],
        ["glowingEdges", "GlwE", [["EdgW", 2], ["EdgB", 6], ["Smth", 5]]],
        ["craquelure", "Crql", [["CrcS", 15], ["CrcD", 6], ["CrcB", 9]]],
        ["grain", "Grn ", [["Intn", 40], ["Cntr", 50], ["Grnt", "GrnR"]]],
        ["mosaicTiles", "MscT", [["TlSz", 12], ["GrtW", 3], ["LghG", 9]]],
        ["patchwork", "Ptch", [["SqrS", 4], ["Rlf ", 8]]],
        ["stainedGlass", "StnG", [["ClSz", 10], ["BrdT", 4], ["LghI", 3]]],
        ["texturizer", "Txtz", [["TxtT", "TxCa"], ["Scln", 100], ["Rlf ", 4], ["LghD", "LDTp"], ["InvT", false]]]
    ];
    function log(text) {
        var file = File(output.fsName + "/rapport.txt");
        file.encoding = "UTF-8";
        if (!file.open("a")) throw Error("Journal indisponible");
        file.writeln(text);
        file.close();
    }
    function render(key) {
        var opt = new PNGSaveOptions();
        opt.compression = 1;
        doc.saveAs(File(output.fsName + "/" + key + ".png"), opt, true, Extension.LOWERCASE);
        log("PNG " + key);
    }
    function apply(item) {
        var desc = new ActionDescriptor();
        desc.putEnumerated(c("GEfk"), c("GEft"), c(item[1]));
        var fields = item[2];
        for (var j = 0; j < fields.length; ++j) {
            var id = c(fields[j][0]), v = fields[j][1];
            if (typeof v === "string") desc.putEnumerated(id, id, c(v));
            else if (typeof v === "boolean") desc.putBoolean(id, v);
            else desc.putInteger(id, v);
        }
        if (item[0] === "neonGlow") {
            var rgb = new ActionDescriptor();
            rgb.putDouble(c("Rd  "), 0);
            rgb.putDouble(c("Grn "), 158.1);
            rgb.putDouble(c("Bl  "), 255);
            desc.putObject(c("Clr "), c("RGBC"), rgb);
        }
        executeAction(c("GEfc"), desc, DialogModes.NO);
    }

    var doc, prior = app.displayDialogs, fg = app.foregroundColor, bg = app.backgroundColor;
    try {
        app.displayDialogs = DialogModes.NO;
        log("Photoshop " + app.version);
        doc = app.open(source);
        if (doc.mode !== DocumentMode.RGB || doc.bitsPerChannel !== BitsPerChannelType.EIGHT ||
            doc.layers.length !== 1 || doc.activeLayer.kind !== LayerKind.NORMAL)
            throw Error("Une mire RVB 8 bits sur un seul calque de pixels est nécessaire");
        var reset = new ActionDescriptor(), ref = new ActionReference();
        ref.putProperty(c("Clr "), c("Clrs"));
        reset.putReference(c("null"), ref);
        executeAction(c("Rset"), reset, DialogModes.NO);
        render("original");
        var initial = doc.activeHistoryState;
        for (var i = 0; i < filters.length; ++i) {
            doc.activeHistoryState = initial;
            log("Filtre " + filters[i][0]);
            apply(filters[i]);
            render(filters[i][0]);
        }
        doc.close(SaveOptions.DONOTSAVECHANGES);
        doc = null;
        log("Succes");
    } catch (e) {
        log("Erreur ligne " + e.line + " " + e.toString());
        if (!sandbox) throw e;
    } finally {
        if (doc) doc.close(SaveOptions.DONOTSAVECHANGES);
        app.displayDialogs = prior;
        app.foregroundColor = fg;
        app.backgroundColor = bg;
    }
}());
