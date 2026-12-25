"""The sale state machine and all database transactions. The only module that changes a sale."""

from soundbox.sales.service import SalesService

__all__ = ["SalesService"]
