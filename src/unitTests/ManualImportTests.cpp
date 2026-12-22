/*======================================================================================================================
 * unitTests/ManualImportTests.cpp is part of Brewtarget, and is copyright the following authors 2026:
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
 =====================================================================================================================*/
#include "unitTests/ManualImportTests.h"

#include <QApplication>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest/QtTest>

#include "Application.h"
#include "database/ObjectStoreWrapper.h"
#include "model/Equipment.h"
#include "serialization/ImportExport.h"
#include "unitTests/TestRegistry.h"

REGISTER_TEST_CLASS(ManualImportTests)

namespace {
   // The importer runs synchronously and pumps Qt events at file boundaries. Answer modal dialogs there,
   // recording observations for assertions after the import returns.
   struct ImportSession {
      QTemporaryDir directory;
      QTimer timer;
      bool const previousInteractive = Application::isInteractive();
      QStringList messageTexts;
      QStringList messageTitles;
      QStringList progressLabels;
      QList<int> values;
      QPointer<QDialog> firstDialog;
      bool sameDialog = true;
      bool protectedWhileBusy = true;
      bool detailsExpanded = false;
      bool detailsToggled = false;
      int summaries = 0;
      int choosers = 0;
      int maximum = -1;
      int completed = -1;
      QString title;
      QString summary;
      QString report;

      explicit ImportSession(bool interactive = true) {
         Application::setInteractive(interactive);
         QObject::connect(&timer, &QTimer::timeout, &timer, [this]() { observe(); });
         timer.start(0);
      }

      ~ImportSession() {
         timer.stop();
         Application::setInteractive(previousInteractive);
      }

      QString file(QString const & stem, bool valid = true) const {
         QFile file{directory.filePath(stem + ".beer")};
         if (!file.open(QIODevice::WriteOnly)) {
            return {};
         }
         QByteArray contents = "{";
         if (valid) {
            QString const name = QString::fromLatin1(QTest::currentTestFunction()) + "-" + stem;
            contents = QString{R"({"DotBeer":{"version":"1.0.0","output_by":"Brewtarget tests",
               "timestamp":"2026-10-26T12:00:00Z","equipments":[{"name":"%1","local_id":"kit",
               "kettle":{"max_volume":{"unit":"l","value":30},"loss":{"unit":"l","value":2}}}]}})"}.arg(name).toUtf8();
         }
         return file.write(contents) == contents.size() ? file.fileName() : QString{};
      }

      void observe() {
         auto * dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
         if (!dialog) {
            return;
         }
         if (auto * box = qobject_cast<QMessageBox *>(dialog)) {
            messageTitles << box->windowTitle();
            messageTexts << box->text();
            box->accept();
            return;
         }
         if (auto * chooser = qobject_cast<QFileDialog *>(dialog)) {
            ++choosers;
            chooser->reject();
            return;
         }
         auto * bar = dialog->findChild<QProgressBar *>();
         auto * buttons = dialog->findChild<QDialogButtonBox *>();
         auto * details = dialog->findChild<QPlainTextEdit *>();
         if (!bar || !buttons || !details) {
            dialog->reject();
            return;
         }
         if (values.isEmpty()) {
            firstDialog = dialog;
         }
         sameDialog &= firstDialog == dialog;
         QStringList labels;
         for (auto * label : dialog->findChildren<QLabel *>()) {
            if (label->isVisible()) {
               labels << label->text();
            }
         }
         auto * close = buttons->button(QDialogButtonBox::Close);
         if (close && !close->isEnabled()) {
            if (values.isEmpty() || values.last() != bar->value()) {
               values << bar->value();
               progressLabels << labels.join(" ");
               QTest::keyClick(dialog, Qt::Key_Escape);
               protectedWhileBusy &= !dialog->close() && dialog->isVisible();
            }
            return;
         }

         ++summaries;
         maximum = bar->maximum();
         completed = bar->value();
         title = dialog->windowTitle();
         summary = labels.join(" ");
         report = details->toPlainText();
         detailsExpanded = details->isVisible();
         for (auto * button : buttons->buttons()) {
            if (button->isCheckable() && button->isVisible()) {
               button->click();
               detailsToggled = details->isVisible() != detailsExpanded;
               button->click();
               detailsToggled &= details->isVisible() == detailsExpanded;
            }
         }
         close->click();
      }
   };
}

void ManualImportTests::testManualSingleFileImport() {
   ImportSession session;
   QVERIFY(ImportExport::importFromFiles("", QStringList{session.file("good")}));
   QVERIFY(!ImportExport::importFromFiles("", QStringList{session.file("bad", false)}));
   QCOMPARE(session.messageTitles, (QStringList{"Success!", "ERROR"}));
   QVERIFY(session.messageTexts[0].contains("good.beer") && session.messageTexts[0].contains("Read"));
   QVERIFY(session.messageTexts[1].contains("Unable to import data from \"bad.beer\""));
   QVERIFY(!ImportExport::importFromFiles(""));
   QCOMPARE(session.choosers, 1);
   QCOMPARE(session.messageTexts.size(), 2);
   QCOMPARE(session.summaries, 0);
}

void ManualImportTests::testManualMultiFileImport() {
   ImportSession session;
   QVERIFY(ImportExport::importFromFiles("", QStringList{session.file("z"), session.file("a")}));
   QCOMPARE(session.messageTitles.size(), 0);
   QCOMPARE(session.summaries, 1);
   QCOMPARE(session.title, "Import complete");
   QVERIFY(session.summary.contains("2 of 2 files imported"));
   QVERIFY(!session.detailsExpanded);
   QVERIFY(session.report.contains("Read"));
   QVERIFY(session.report.indexOf("z.beer") >= 0 && session.report.indexOf("z.beer") < session.report.indexOf("a.beer"));
}

void ManualImportTests::testManualMultiFilePartialFailure() {
   ImportSession session;
   QVERIFY(!ImportExport::importFromFiles("", QStringList{session.file("bad", false), session.file("later")}));
   QCOMPARE(session.messageTitles.size(), 0);
   QCOMPARE(session.summaries, 1);
   QCOMPARE(session.title, "Import incomplete");
   QVERIFY(session.summary.contains("1 of 2 files imported"));
   QVERIFY(session.detailsExpanded);
   QVERIFY(session.report.contains("Failed to import bad.beer"));
   QVERIFY(session.report.contains("Parsing failed"));
   QVERIFY(session.report.contains("later.beer") && session.report.contains("Read"));
}

void ManualImportTests::testManualMultiFileAllFailed() {
   ImportSession session;
   QVERIFY(!ImportExport::importFromFiles("", QStringList{session.file("one", false), session.file("two", false)}));
   QCOMPARE(session.messageTitles.size(), 0);
   QCOMPARE(session.summaries, 1);
   QCOMPARE(session.title, "Import incomplete");
   QVERIFY(session.summary.contains("0 of 2 files imported"));
   QVERIFY(session.detailsExpanded);
   QVERIFY(session.report.contains("Failed to import one.beer") && session.report.contains("Failed to import two.beer"));
}

void ManualImportTests::testManualImportTargetFolder() {
   ImportSession session;
   QString const folder{"Manual imports/Equipment"};
   QVERIFY(ImportExport::importFromFiles(folder, QStringList{session.file("first"), session.file("second")}));
   for (QString const & stem : QStringList{"first", "second"}) {
      auto const name = QString::fromLatin1(QTest::currentTestFunction()) + "-" + stem;
      auto const * item = ObjectStoreWrapper::findFirstMatching<Equipment>(
         [&name](Equipment const * equipment) { return equipment->name() == name; });
      QVERIFY(item);
      QCOMPARE(item->containedInFolderPath(), folder);
   }
}

void ManualImportTests::testManualImportProgressLifecycle() {
   ImportSession session;
   QVERIFY(ImportExport::importFromFiles("", QStringList{session.file("first"), session.file("second")}));
   QCOMPARE(session.values, (QList<int>{0, 1}));
   QCOMPARE(session.maximum, 2);
   QCOMPARE(session.completed, 2);
   QVERIFY(session.progressLabels[0].contains("Importing file 1 of 2") && session.progressLabels[0].contains("first.beer"));
   QVERIFY(session.progressLabels[1].contains("Importing file 2 of 2") && session.progressLabels[1].contains("second.beer"));
   QVERIFY(session.sameDialog && session.protectedWhileBusy && session.detailsToggled);
   QCOMPARE(session.summaries, 1);
}

void ManualImportTests::testManualImportNonInteractive() {
   ImportSession session{false};
   QVERIFY(ImportExport::importFromFiles("", QStringList{session.file("one"), session.file("two")}));
   QVERIFY(!ImportExport::importFromFiles("", QStringList{session.file("bad", false), session.file("three")}));
   QVERIFY(session.values.isEmpty());
   QVERIFY(session.messageTitles.isEmpty());
   QCOMPARE(session.summaries, 0);
}
