/*╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌
 * widgets/ImportProgressDialog.cpp is part of Brewtarget, and is copyright the following authors 2021-2026:
 *   • Rodrigo F Andreoli <rodrigoandriollo@gmail.com>
 *
 * Brewtarget is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * Brewtarget is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
 * warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with this program.  If not, see
 * <http://www.gnu.org/licenses/>.
 ╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌╌*/
#include "widgets/ImportProgressDialog.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QEventLoop>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

ImportProgressDialog::ImportProgressDialog(Mode mode, int total, QWidget * parent) :
   QDialog{parent, mode == Mode::Startup ? Qt::WindowStaysOnTopHint : Qt::WindowFlags{}},
   mode{mode},
   status{new QLabel{this}},
   fileName{new QLabel{this}},
   progress{new QProgressBar{this}},
   details{new QPlainTextEdit{this}},
   buttons{new QDialogButtonBox{QDialogButtonBox::Close, this}} {
   this->setWindowTitle(mode == Mode::Startup ? QObject::tr("Importing default content") : QObject::tr("Importing files"));
   this->setModal(true);
   this->setMinimumWidth(420);
   this->setWindowFlag(Qt::WindowContextHelpButtonHint, false);
   this->status->setWordWrap(true);
   this->fileName->setWordWrap(true);
   this->fileName->setTextFormat(Qt::PlainText);
   this->progress->setRange(0, total);
   this->progress->setValue(0);
   this->details->setReadOnly(true);
   this->details->hide();
   this->toggleDetails = this->buttons->addButton(QObject::tr("Show details"), QDialogButtonBox::ActionRole);
   this->toggleDetails->setCheckable(true);
   this->toggleDetails->hide();
   this->buttons->button(QDialogButtonBox::Close)->setEnabled(false);

   auto * layout = new QVBoxLayout{this};
   layout->addWidget(this->status);
   layout->addWidget(this->fileName);
   layout->addWidget(this->progress);
   layout->addWidget(this->details);
   layout->addWidget(this->buttons);
   connect(this->buttons, &QDialogButtonBox::rejected, this, [this]() { this->reject(); });
   connect(this->toggleDetails, &QPushButton::toggled, this, [this](bool visible) {
      this->details->setVisible(visible);
      this->toggleDetails->setText(visible ? QObject::tr("Hide details") : QObject::tr("Show details"));
      this->adjustSize();
   });
}

void ImportProgressDialog::importing(int number, QString const & name) {
   this->status->setText(QObject::tr("Importing file %1 of %2").arg(number).arg(this->progress->maximum()));
   this->fileName->setText(name);
   this->fileName->show();
   this->show();
   this->raise();
   QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
}

void ImportProgressDialog::fileFinished(int number) {
   this->progress->setValue(number);
}

void ImportProgressDialog::finalizing() {
   this->status->setText(QObject::tr("Finalizing"));
   this->fileName->hide();
   QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
}

void ImportProgressDialog::showSummary(bool succeeded, int imported, QStringList const & reports) {
   int const total = this->progress->maximum();
   if (this->mode == Mode::Startup) {
      this->setWindowTitle(succeeded ? QObject::tr("Default content updated") :
                                       QObject::tr("Default content update incomplete"));
      QString const summary = succeeded
         ? (total == 1
               ? QObject::tr("Default content updated — %1 of 1 file imported").arg(imported)
               : QObject::tr("Default content updated — %1 of %2 files imported").arg(imported).arg(total))
         : (total == 1
               ? QObject::tr("Default content update incomplete — %1 of 1 file imported").arg(imported)
               : QObject::tr("Default content update incomplete — %1 of %2 files imported").arg(imported).arg(total));
      this->status->setText(summary);
   } else {
      this->setWindowTitle(succeeded ? QObject::tr("Import complete") : QObject::tr("Import incomplete"));
      this->status->setText(QObject::tr("%1 of %2 files imported").arg(imported).arg(total));
   }
   this->fileName->hide();
   this->details->setPlainText(reports.join("\n\n"));
   this->toggleDetails->show();
   this->toggleDetails->setChecked(!succeeded);
   this->buttons->button(QDialogButtonBox::Close)->setEnabled(true);
   this->buttons->button(QDialogButtonBox::Close)->setFocus();
   this->raise();
   this->exec();
}

void ImportProgressDialog::reject() {
   // Importers also process Qt events. Ignore Escape and window-manager close requests until the summary.
   if (this->buttons->button(QDialogButtonBox::Close)->isEnabled()) {
      QDialog::reject();
   }
}
