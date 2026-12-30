#include "panelcommands.h"
#include <QAction>
#include <QCoreApplication>
#include <QMenu>

QString PanelCommand::label() const { return context ? QCoreApplication::translate(context, text) : QString(); }

QString PanelCommand::menuId() const { return QStringLiteral("panel:%1/%2").arg(QLatin1String(panel), QLatin1String(id)); }

// Les libellés sont ceux des panneaux : leurs traductions existent déjà dans le contexte du panneau
const std::vector<PanelCommand>& panelCommands()
{
    static const std::vector<PanelCommand> rows = {
        {"panel.actions.buttonMode", "actions", "ActionsPanel", "Mode Bouton"},
        {"panel.actions.newAction", "actions", "ActionsPanel", "Nouvelle action…"},
        {"panel.actions.newSet", "actions", "ActionsPanel", "Nouvel ensemble…"},
        {"panel.actions.duplicate", "actions", "ActionsPanel", "Dupliquer"},
        {"panel.actions.delete", "actions", "ActionsPanel", "Supprimer"},
        {"panel.actions.play", "actions", "ActionsPanel", "Exécuter"},
        {"panel.actions.startRecording", "actions", "ActionsPanel", "Commencer l'enregistrement"},
        {"panel.actions.recordAgain", "actions", "ActionsPanel", "Enregistrer à nouveau…"},
        {"panel.actions.insertMenuItem", "actions", "ActionsPanel", "Insérer une commande de menu…"},
        {"panel.actions.insertStop", "actions", "ActionsPanel", "Insérer un point d'arrêt…"},
        {"panel.actions.insertPath", "actions", "ActionsPanel", "Insérer des tracés"},
        {"panel.actions.actionOptions", "actions", "ActionsPanel", "Options d'action…"},
        {"panel.actions.playbackOptions", "actions", "ActionsPanel", "Options d'exécution…"},
        {"panel.actions.allowToolRecording", "actions", "ActionsPanel", "Permettre l'enregistrement d'outil"},
        {"panel.actions.clearAll", "actions", "ActionsPanel", "Effacer toutes les actions"},
        {"panel.actions.reset", "actions", "ActionsPanel", "Réinitialiser les actions"},
        {"panel.actions.load", "actions", "ActionsPanel", "Charger des actions…"},
        {"panel.actions.replace", "actions", "ActionsPanel", "Remplacer les actions…"},
        {"panel.actions.save", "actions", "ActionsPanel", "Enregistrer des actions…"},

        {"panel.brushes.gridView", "brushes", "BrushesPanel", "Vue en grille"},
        {"panel.brushes.listView", "brushes", "BrushesPanel", "Vue en liste"},
        {"panel.brushes.new", "brushes", "BrushesPanel", "Nouvelle forme prédéfinie…"},
        {"panel.brushes.delete", "brushes", "BrushesPanel", "Supprimer la sélection"},
        {"panel.brushes.import", "brushes", "BrushesPanel", "Importer des formes…"},
        {"panel.brushes.export", "brushes", "BrushesPanel", "Exporter les formes sélectionnées…"},

        {"panel.brushSettings.new", "brushSettings", "BrushSettingsPanel", "Nouvelle forme prédéfinie…"},
        {"panel.brushSettings.clearControls", "brushSettings", "BrushSettingsPanel", "Effacer les commandes de forme"},

        {"panel.channels.duplicate", "channels", "ChannelsPanel", "Dupliquer la couche…"},
        {"panel.channels.delete", "channels", "ChannelsPanel", "Supprimer la couche"},
        {"panel.channels.new", "channels", "ChannelsPanel", "Nouvelle couche…"},
        {"panel.channels.newSpot", "channels", "ChannelsPanel", "Nouvelle couche de ton direct…"},
        {"panel.channels.options", "channels", "ChannelsPanel", "Options de couche…"},
        {"panel.channels.mergeSpot", "channels", "ChannelsPanel", "Fusionner la couche de ton direct"},
        {"panel.channels.split", "channels", "ChannelsPanel", "Diviser les couches"},
        {"panel.channels.merge", "channels", "ChannelsPanel", "Fusionner les couches…"},

        {"panel.character.orientation", "character", "CharacterPanel", "Changer l'orientation du texte"},
        {"panel.character.standardVerticalRoman", "character", "CharacterPanel", "Alignement vertical standard des caractères romains"},
        // Mêmes commandes que Texte › OpenType
        {"type.openType.standardLigatures", "character", "CharacterPanel", "Ligatures standard"},
        {"type.openType.contextualAlternates", "character", "CharacterPanel", "Variantes contextuelles"},
        {"type.openType.discretionaryLigatures", "character", "CharacterPanel", "Ligatures conditionnelles"},
        {"type.openType.swash", "character", "CharacterPanel", "Lettres ornées"},
        {"type.openType.stylisticAlternates", "character", "CharacterPanel", "Variantes stylistiques"},
        {"type.openType.titlingAlternates", "character", "CharacterPanel", "Variantes de titrage"},
        {"type.openType.ordinals", "character", "CharacterPanel", "Ordinaux"},
        {"type.openType.fractions", "character", "CharacterPanel", "Fractions"},
        {"type.openType.proportionalMetrics", "character", nullptr, ""},
        {"type.openType.kana", "character", nullptr, ""},
        {"type.openType.romanItalics", "character", nullptr, ""},
        {"panel.character.fauxBold", "character", "CharacterPanel", "Faux gras"},
        {"panel.character.fauxItalic", "character", "CharacterPanel", "Faux italique"},
        {"panel.character.allCaps", "character", "CharacterPanel", "Capitales"},
        {"panel.character.smallCaps", "character", "CharacterPanel", "Petites capitales"},
        {"panel.character.superscript", "character", "CharacterPanel", "Exposant"},
        {"panel.character.subscript", "character", "CharacterPanel", "Indice"},
        {"panel.character.underline", "character", "CharacterPanel", "Souligné"},
        {"panel.character.strikethrough", "character", "CharacterPanel", "Barré"},
        {"panel.character.reset", "character", "CharacterPanel", "Réinitialiser les caractères"},

        {"panel.characterStyles.clearOverride", "characterStyles", "TextStylesPanel", "Effacer le remplacement"},
        {"panel.characterStyles.redefine", "characterStyles", "TextStylesPanel", "Redéfinir le style"},
        {"panel.characterStyles.load", "characterStyles", "TextStylesPanel", "Charger les styles de caractères…"},
        {"panel.characterStyles.new", "characterStyles", "TextStylesPanel", "Nouveau style"},
        {"panel.characterStyles.duplicate", "characterStyles", "TextStylesPanel", "Dupliquer le style"},
        {"panel.characterStyles.delete", "characterStyles", "TextStylesPanel", "Supprimer le style"},
        {"panel.characterStyles.options", "characterStyles", "TextStylesPanel", "Options de style…"},

        {"panel.color.hueCube", "color", "ColorPanel", "Cube de teinte"},
        {"panel.color.brightnessCube", "color", "ColorPanel", "Cube de luminosité"},
        {"panel.color.wheel", "color", "ColorPanel", "Roue chromatique"},
        {"panel.color.grayscale", "color", "ColorPanel", "Curseur Niveaux de gris"},
        {"panel.color.rgb", "color", "ColorPanel", "Curseurs RVB"},
        {"panel.color.hsb", "color", "ColorPanel", "Curseurs TSL"},
        {"panel.color.cmyk", "color", "ColorPanel", "Curseurs CMJN"},
        {"panel.color.lab", "color", "ColorPanel", "Curseurs Lab"},
        {"panel.color.web", "color", "ColorPanel", "Curseurs Couleurs Web"},
        {"panel.color.copyHtml", "color", "ColorPanel", "Copier la couleur en HTML"},
        {"panel.color.copyHex", "color", "ColorPanel", "Copier le code hexadécimal de la couleur"},
        {"panel.color.rgbSpectrum", "color", "ColorPanel", "Spectre RVB"},
        {"panel.color.cmykSpectrum", "color", "ColorPanel", "Spectre CMJN"},
        {"panel.color.grayscaleRamp", "color", "ColorPanel", "Rampe de gris"},
        {"panel.color.currentColors", "color", "ColorPanel", "Couleurs actuelles"},
        {"panel.color.webSafeRamp", "color", "ColorPanel", "Rampe en couleurs Web"},

        {"panel.gradients.rename", "gradients", "GradientPicker", "Renommer le dégradé…", "Renommer le groupe…"},
        {"panel.gradients.delete", "gradients", "GradientPicker", "Supprimer le dégradé…", "Supprimer le groupe…"},
        {"panel.gradients.import", "gradients", "GradientPicker", "Importer des dégradés…"},
        {"panel.gradients.export", "gradients", "GradientPicker", "Exporter les dégradés sélectionnés…"},
        {"panel.gradients.appendLegacy", "gradients", "GradientPicker", "Dégradés hérités"},

        {"panel.histogram.uncachedRefresh", "histogram", "HistogramPanel", "Actualisation sans cache"},
        {"panel.histogram.compact", "histogram", "HistogramPanel", "Vue compacte"},
        {"panel.histogram.expanded", "histogram", "HistogramPanel", "Vue étendue"},
        {"panel.histogram.allChannels", "histogram", "HistogramPanel", "Vue de toutes les couches"},
        {"panel.histogram.statistics", "histogram", "HistogramPanel", "Afficher les statistiques"},
        {"panel.histogram.channelsInColor", "histogram", "HistogramPanel", "Afficher les couches en couleur"},

        {"history.stepForward", "history", "HistoryPanel", "Avancer d'un pas"},
        {"history.stepBackward", "history", "HistoryPanel", "Reculer d'un pas"},
        {"history.newSnapshot", "history", "HistoryPanel", "Nouvel instantané…"},
        {"history.deleteState", "history", "HistoryPanel", "Supprimer"},
        {"history.clear", "history", "HistoryPanel", "Effacer l'historique"},
        {"history.newDocument", "history", "HistoryPanel", "Nouveau document"},
        {"history.store", "history", "HistoryPanel", "Enregistrer l'historique avec le document"},
        {"history.purgeFile", "history", "HistoryPanel", "Purger l'historique du fichier…"},
        {"history.options", "history", "HistoryPanel", "Options d'historique…"},

        {"panel.info.colorSamplers", "info", "MainWindow", "Échantillonnages de couleur"},
        {"panel.info.options", "info", "MainWindow", "Options de panneau…"},

        // Les autres lignes du panneau Calques sont des commandes du menu Calque
        {"panel.layers.showFilters", "layers", "MainWindow", "Afficher les filtres"},
        {"panel.layers.options", "layers", "MainWindow", "Options de panneau…"},
        {"panel.layers.collapseAllGroups", "layers", "MainWindow", "Réduire tous les groupes"},
        {"panel.layers.clipThumbnails", "layers", "MainWindow", "Découper les vignettes aux limites du calque"},

        {"panel.navigator.options", "navigator", "NavigatorPanel", "Options de panneau…"},

        {"panel.paragraph.justification", "paragraph", "ParagraphPanel", "Justification…"},
        {"panel.paragraph.hyphenation", "paragraph", "ParagraphPanel", "Césure…"},
        {"panel.paragraph.hanging", "paragraph", "ParagraphPanel", "Ponctuation marginale romaine"},
        {"panel.paragraph.reset", "paragraph", "ParagraphPanel", "Réinitialiser le paragraphe"},

        {"panel.paragraphStyles.clearOverride", "paragraphStyles", "TextStylesPanel", "Effacer le remplacement"},
        {"panel.paragraphStyles.redefine", "paragraphStyles", "TextStylesPanel", "Redéfinir le style"},
        {"panel.paragraphStyles.load", "paragraphStyles", "TextStylesPanel", "Charger les styles de paragraphe…"},
        {"panel.paragraphStyles.new", "paragraphStyles", "TextStylesPanel", "Nouveau style"},
        {"panel.paragraphStyles.duplicate", "paragraphStyles", "TextStylesPanel", "Dupliquer le style"},
        {"panel.paragraphStyles.delete", "paragraphStyles", "TextStylesPanel", "Supprimer le style"},
        {"panel.paragraphStyles.options", "paragraphStyles", "TextStylesPanel", "Options de style…"},

        {"panel.patterns.new", "patterns", "PatternPicker", "Nouveau motif…"},
        {"panel.patterns.import", "patterns", "PatternPicker", "Importer des motifs…"},
        {"panel.patterns.export", "patterns", "PatternPicker", "Exporter les motifs sélectionnés…"},
        {"panel.patterns.rename", "patterns", "PatternPicker", "Renommer le motif…"},
        {"panel.patterns.delete", "patterns", "PatternPicker", "Supprimer les motifs sélectionnés…"},

        // Avec le masque de fusion pour cible
        {"panel.properties.maskOptions", "properties", "MainWindow", "Options du masque de fusion…"},
        {"panel.properties.addMask", "properties", "MainWindow", "Ajouter le masque à la sélection"},
        {"panel.properties.subtractMask", "properties", "MainWindow", "Soustraire le masque de la sélection"},
        {"panel.properties.intersectMask", "properties", "MainWindow", "Intersection du masque avec la sélection"},
        // Avec un calque Filtre photo, Isohélie, Niveaux ou Vibrance
        {"panel.properties.autoSelectParameter", "properties", "PropertiesPanel", "Sélection automatique du paramètre"},
        {"panel.properties.resetPhotoFilters", "properties", "MainWindow", "Réinitialiser les filtres photo"},
        {"panel.properties.resetPosterize", "properties", "PropertiesPanel", "Réinitialiser l'isohélie"},
        {"panel.properties.saveLevelsPreset", "properties", "PropertiesPanel", "Enregistrer le paramètre prédéfini de niveaux…"},
        {"panel.properties.loadLevelsPreset", "properties", "PropertiesPanel", "Charger le paramètre prédéfini de niveaux…"},
        {"panel.properties.deleteLevelsPreset", "properties", "PropertiesPanel", "Supprimer le paramètre prédéfini actif"},
        {"panel.properties.levelsAutoOptions", "properties", "PropertiesPanel", "Options automatiques…"},
        {"panel.properties.levelsClipping", "properties", "PropertiesPanel", "Afficher l'écrêtage des points noir et blanc"},
        {"panel.properties.resetLevels", "properties", "PropertiesPanel", "Réinitialiser les niveaux"},
        {"panel.properties.resetVibrance", "properties", "PropertiesPanel", "Réinitialiser la vibrance"},

        {"panel.styles.gridView", "styles", "StylePicker", "Vue en grille"},
        {"panel.styles.listView", "styles", "StylePicker", "Vue en liste"},
        {"panel.styles.newGroup", "styles", "StylePicker", "Nouveau groupe…"},
        {"panel.styles.load", "styles", "StylePicker", "Charger…"},
        {"panel.styles.save", "styles", "StylePicker", "Enregistrer…"},

        {"panel.swatches.new", "swatches", "SwatchesPanel", "Nouvelle nuance…"},
        {"panel.swatches.newGroup", "swatches", "SwatchesPanel", "Nouveau groupe de nuances…"},
        {"panel.swatches.import", "swatches", "SwatchesPanel", "Importer des nuances…"},
        {"panel.swatches.replace", "swatches", "SwatchesPanel", "Remplacer les nuances…"},
        {"panel.swatches.export", "swatches", "SwatchesPanel", "Exporter les nuances…"},
        {"panel.swatches.exportAct", "swatches", "SwatchesPanel", "Exporter les nuances au format ACT…"},
        {"panel.swatches.exportAse", "swatches", "SwatchesPanel", "Exporter les nuances pour l'échange…"},
        {"panel.swatches.reset", "swatches", "SwatchesPanel", "Réinitialiser les nuances"},

        {"panel.toolPresets.new", "toolPresets", "ToolPresetList", "Créer un outil prédéfini…"},
        {"panel.toolPresets.delete", "toolPresets", "ToolPresetList", "Supprimer l'outil prédéfini"},
        {"panel.toolPresets.reset", "toolPresets", "ToolPresetList", "Réinitialiser les outils prédéfinis…"},
        {"panel.toolPresets.load", "toolPresets", "ToolPresetList", "Charger des outils prédéfinis…"},
        {"panel.toolPresets.save", "toolPresets", "ToolPresetList", "Enregistrer les outils prédéfinis…"},
        {"panel.toolPresets.replace", "toolPresets", "ToolPresetList", "Remplacer les outils prédéfinis…"},
        {"panel.toolPresets.convert", "toolPresets", "ToolPresetList", "Convertir en forme prédéfinie"},
        {"panel.toolPresets.convertAll", "toolPresets", "ToolPresetList", "Tout convertir en formes prédéfinies…"},
        {"panel.toolPresets.sortByTool", "toolPresets", "ToolPresetList", "Trier par outil"},
        {"panel.toolPresets.showAll", "toolPresets", "ToolPresetList", "Afficher tous les outils prédéfinis"},
        {"panel.toolPresets.showCurrent", "toolPresets", "ToolPresetList", "Afficher les outils prédéfinis de l'outil actif"},
        {"panel.toolPresets.textOnly", "toolPresets", "ToolPresetList", "Texte seulement"},
        {"panel.toolPresets.smallList", "toolPresets", "ToolPresetList", "Petite liste"},
        {"panel.toolPresets.largeList", "toolPresets", "ToolPresetList", "Grande liste"},
        {"panel.toolPresets.resetTool", "toolPresets", "ToolPresetList", "Réinitialiser l'outil"},
        {"panel.toolPresets.resetAllTools", "toolPresets", "ToolPresetList", "Réinitialiser tous les outils"},
        {"panel.toolPresets.manager", "toolPresets", "ToolPresetList", "Gestionnaire des paramètres prédéfinis…"},
        {"panel.toolPresets.printSize", "toolPresets", "ToolPresetLibrary", "Formats d'impression"},
        {"panel.toolPresets.typeSize", "toolPresets", "ToolPresetLibrary", "Tailles de texte"},
    };
    return rows;
}

QAction* panelRow(const QMenu& menu, const PanelCommand& command, const QString& shared)
{
    QStringList labels;
    if (command.context) labels << command.label();
    if (command.other) labels << QCoreApplication::translate(command.context, command.other);
    if (labels.isEmpty()) labels << shared;
    for (QAction* a : menu.actions()) {
        if (const QMenu* sub = a->menu()) {
            if (QAction* found = panelRow(*sub, command, shared)) return found;
        } else if (!a->isSeparator() && labels.contains(a->text())) return a;
    }
    return nullptr;
}
