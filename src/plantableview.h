#pragma once
#include "tableview.h"

class PlanTableView : public TableView
{
public:
  explicit PlanTableView(QWidget* parent = nullptr);
  /** @brief Asks for a new entry and adds it; nothing is added unless the dialog is accepted. */
  void add_entry();

private:
  void open_period_edit(const QModelIndex& index);
  void delete_selected_entries();
  std::unique_ptr<QAbstractItemDelegate> m_period_delegate;
  std::unique_ptr<QAbstractItemDelegate> m_kind_delegate;
  std::unique_ptr<QAbstractItemDelegate> m_share_delegate;
};
