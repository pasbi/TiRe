#pragma once

#include <QTableView>

class TableView : public QTableView
{
  Q_OBJECT
public:
  explicit TableView(QWidget* parent = nullptr);
  void setModel(QAbstractItemModel* model) override;
  /**
   * @brief The width that shows every column of known content in full and keeps enough of the
   *  first one to tell two names apart.
   */
  [[nodiscard]] int readable_width() const;
  /** @brief Never narrower than readable_width(): what the window makes room for. */
  [[nodiscard]] QSize minimumSizeHint() const override;

protected:
  void resizeEvent(QResizeEvent* event) override;

private:
  void update_column_widths();
};

[[nodiscard]] TableView& setup_ui_with_single_table_view(QWidget* container);
