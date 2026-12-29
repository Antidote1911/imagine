#include "common.h"


class UiTest458ObjetsA : public UiTests {
    Q_OBJECT
private slots:
    // Un essai qui change une préférence la rend au suivant : Preferences::save() seul n'écrit rien d'une copie intacte
    void preferencesAreRestored458()
    {
        const Preferences initial = Preferences::load();
        Preferences changed = initial;
        changed.largeTabs = !changed.largeTabs;
        changed.typeUnit = changed.typeUnit == 1 ? 2 : 1;
        changed.save();
        QCOMPARE(Preferences::load(), changed);
        restorePreferences(initial);
        QCOMPARE(Preferences::load(), initial);
    }
};

static const UiTestsIn<UiTest458ObjetsA> registered;
#include "test_458_objetsa.moc"
