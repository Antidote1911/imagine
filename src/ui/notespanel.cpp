#include "notespanel.h"

#include "icons.h"
#include "session.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPlainTextEdit>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

NotesPanel::NotesPanel(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->addWidget(author_ = new QLabel);
    layout->addWidget(text_ = new QPlainTextEdit, 1);
    text_->installEventFilter(this);
    auto* row = new QHBoxLayout;
    const auto button = [this, row](const char* icon, const QString& tip) {
        auto* b = new QToolButton;
        b->setIcon(icons::get(QLatin1String(icon)));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        row->addWidget(b);
        return b;
    };
    previous_ = button("chevron-left", tr("Sélectionner l'annotation précédente"));
    next_ = button("chevron-right", tr("Sélectionner l'annotation suivante"));
    row->addWidget(counter_ = new QLabel);
    row->addStretch();
    delete_ = button("trash-2", tr("Supprimer l'annotation"));
    layout->addLayout(row);

    // Le texte va à la note après une courte pause de saisie : un seul état d'historique par phrase
    save_ = new QTimer(this);
    save_->setSingleShot(true);
    save_->setInterval(700);
    connect(save_, &QTimer::timeout, this, &NotesPanel::flush);
    connect(text_, &QPlainTextEdit::textChanged, this, [this] {
        if (!session_) return;
        editing_ = session_->selectedNote();
        save_->start();
    });
    connect(previous_, &QToolButton::clicked, this, [this] { step(-1); });
    connect(next_, &QToolButton::clicked, this, [this] { step(1); });
    connect(delete_, &QToolButton::clicked, this, [this] {
        flush();
        if (session_ && session_->selectedNote() >= 0) emit deleteRequested(session_->selectedNote());
    });
    refresh();
}

void NotesPanel::setSession(Session* session)
{
    flush();
    if (session_) disconnect(session_, nullptr, this, nullptr);
    session_ = session;
    if (session_) connect(session_, &Session::notesChanged, this, &NotesPanel::refresh);
    refresh();
}

// Échap garde le texte saisi et quitte le champ (PhotoCraft #33478)
bool NotesPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == text_ && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
        event->accept();
        if (event->type() == QEvent::KeyPress) {
            flush();
            text_->clearFocus();
        }
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void NotesPanel::flush()
{
    save_->stop();
    if (!session_ || editing_ < 0) return;
    const int index = editing_;
    editing_ = -1;
    session_->setNoteText(index, text_->toPlainText());
}

void NotesPanel::step(int delta)
{
    if (!session_) return;
    flush();
    const int n = static_cast<int>(session_->doc().notes.size());
    const int i = session_->selectedNote();
    if (n < 2 || i < 0) return;
    session_->selectNote((i + delta + n) % n);
}

QString NotesPanel::counter() const { return counter_->text(); }

void NotesPanel::refresh()
{
    const int n = session_ ? static_cast<int>(session_->doc().notes.size()) : 0;
    const int i = session_ ? session_->selectedNote() : -1;
    if (editing_ >= 0 && editing_ != i) flush(); // une autre note est choisie : la saisie en cours va à la sienne
    // Une annotation choisie mais vide n'a pas d'invite (PhotoCraft)
    text_->setPlaceholderText(i >= 0 ? QString() : session_ && !n ? tr("Ajoutez une annotation avec l'outil Annotation")
                                                                  : tr("Cliquez sur une annotation pour l'afficher ou la modifier"));
    const img::Note* note = i >= 0 ? &session_->doc().notes[static_cast<size_t>(i)] : nullptr;
    author_->setText(note ? QString::fromStdString(note->author) : QString());
    if (editing_ < 0) {
        const QSignalBlocker block(text_);
        const QString t = note ? QString::fromStdString(note->text) : QString();
        if (text_->toPlainText() != t) text_->setPlainText(t);
    }
    text_->setEnabled(note != nullptr);
    previous_->setEnabled(n > 1 && note);
    next_->setEnabled(n > 1 && note);
    delete_->setEnabled(note != nullptr);
    counter_->setText(note ? QStringLiteral("%1 / %2").arg(i + 1).arg(n) : QString());
}
